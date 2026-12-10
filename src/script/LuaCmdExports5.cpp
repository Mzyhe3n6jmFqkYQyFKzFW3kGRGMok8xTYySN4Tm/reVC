#include "common.h"

#include "LuaCmdExports.h"
#include "Script.h"
#include "ScriptCommands.h"
#include "ScriptThreads.h"

#include "AnimManager.h"
#include "AudioManager.h"
#include "Automobile.h"
#include "CarCtrl.h"
#include "ColStore.h"
#include "Coronas.h"
#include "CutsceneMgr.h"
#include "DMAudio.h"
#include "Explosion.h"
#include "Fluff.h"
#include "GameLogic.h"
#include "General.h"
#include "Glass.h"
#include "Hud.h"
#include "MBlur.h"
#include "Messages.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Object.h"
#include "PathFind.h"
#include "Ped.h"
#include "Pickups.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Population.h"
#include "Radar.h"
#include "RoadBlocks.h"
#include "Ropes.h"
#include "SetPieces.h"
#include "SpecialFX.h"
#include "Stats.h"
#include "Streaming.h"
#include "Text.h"
#include "Timecycle.h"
#include "Timer.h"
#include "User.h"
#include "Vehicle.h"
#include "VehicleModelInfo.h"
#include "Wanted.h"
#include "Weapon.h"
#include "World.h"
#include "Zones.h"
#include "main.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Opcodes 1200..1399: the command bodies of that block, as methods on their
// modules.
//
// A converted script calls Cmd.NAME(...), which is the Lua wrapper in
// core/cmd/generated/, and that wrapper calls the method here:
// peds.getWeaponInSlot, vehicles.setForwardSpeed, and so on. The opcode switch
// is gone; a command with no method here is one the port does not reach.
//
// Arguments are read in the command dictionary's order and type (the table in
// utils/opcodes: OP_INT is an integer, OP_FLOAT a number, OP_STRING a text key),
// and results are pushed in the order the command produced them, with the
// condition after them when the command asks a question.
//
// A handle that no longer names anything is a Lua error, which is what the
// body's script_assert said. The four bodies that answered a gone handle
// instead (isDrowningInWater, doesExist, clearLastDamageEntity,
// hasBeenDamaged) still answer it here. A player slot is checked against
// NUMPLAYERS: the byte code read CWorld::Players with whatever number the
// script held, which a converted script never got wrong but a Lua call must
// not turn into a write past the array.

// The eight characters the script space held as a text key, copied the way
// CTheScripts::ReadTextLabelFromScript copied it out of the command that was
// being run.
static void TextKey(lua_State *L, int index, char *buf) {
  const char *key = luaL_checkstring(L, index);
  strncpy(buf, key, KEY_LENGTH_IN_SCRIPT);
  buf[KEY_LENGTH_IN_SCRIPT - 1] = '\0';
}

// The entity a handle names. A negative handle is not an index and the pool
// would read behind its own flags for one, so it fails like an empty slot.
static CPed *PedOrNil(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  return handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
}

static CPed *PedAt(lua_State *L, int index) {
  CPed *ped = PedOrNil(L, index);
  if (ped == nil)
    luaL_error(L, "peds: ped handle %d is gone",
               (int)luaL_checkinteger(L, index));
  return ped;
}

static CVehicle *VehicleAt(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  CVehicle *vehicle =
      handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  if (vehicle == nil)
    luaL_error(L, "vehicles: vehicle handle %d is gone",
               (int)luaL_checkinteger(L, index));
  return vehicle;
}

static CObject *ObjectAt(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  CObject *object = handle >= 0 ? CPools::GetObjectPool()->GetAt(handle) : nil;
  if (object == nil)
    luaL_error(L, "objects: object handle %d is gone",
               (int)luaL_checkinteger(L, index));
  return object;
}

static CPlayerInfo *PlayerAt(lua_State *L, int index) {
  int32 slot = (int32)luaL_checkinteger(L, index);
  if (slot < 0 || slot >= NUMPLAYERS)
    luaL_error(L, "player: %d is not a player slot",
               (int)luaL_checkinteger(L, index));
  return &CWorld::Players[slot];
}

// The player's character, for the bodies that asserted it.
static CPlayerPed *PlayerPedAt(lua_State *L, int index) {
  CPlayerPed *ped = PlayerAt(L, index)->m_pPed;
  if (ped == nil)
    luaL_error(L, "player: player %d has no ped",
               (int)luaL_checkinteger(L, index));
  return ped;
}

// The id an area test draws its ground indicator under: the command itself, so
// two area tests of one thread get two markers.
static uintptr CmdOwner(lua_State *L) { return ScriptCommandId(L); }

// 1209 GET_CHAR_WEAPON_IN_SLOT: the weapon in one of his slots, its total ammo
// and the pickup model that carries it. The slot is the script's numbering,
// which starts at one.
static int l_peds_getweaponinslot(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 slot = (int32)luaL_checkinteger(L, 2);
  int32 type = ped->GetWeapon(slot - 1).m_eWeaponType;
  int32 ammo = ped->GetWeapon(slot - 1).m_nAmmoTotal;
  lua_pushinteger(L, type);
  lua_pushinteger(L, ammo);
  lua_pushinteger(L, CPickups::ModelForWeapon((eWeaponType)type));
  return 3;
}

// 1210 GET_CLOSEST_STRAIGHT_ROAD: the straightest stretch of car path near a
// point, as its two ends and the angle between them. A point with no road
// nearby answers seven zeroes, which is what the body left in the slots.
static int l_script_getcloseststraightroad(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  float minDist = (float)luaL_checknumber(L, 4);
  float maxDist = (float)luaL_checknumber(L, 5);
  int node1, node2;
  float angle;

  ThePaths.FindNodePairClosestToCoors(pos, PATH_CAR, &node1, &node2, &angle,
                                      minDist, maxDist, true, true);
  if (node1 == -1) {
    for (int i = 0; i < 7; i++)
      lua_pushnumber(L, 0.0f);
    return 7;
  }
  CVector from = ThePaths.FindNodeCoorsForScript(node1);
  CVector to = ThePaths.FindNodeCoorsForScript(node2);
  lua_pushnumber(L, from.x);
  lua_pushnumber(L, from.y);
  lua_pushnumber(L, from.z);
  lua_pushnumber(L, to.x);
  lua_pushnumber(L, to.y);
  lua_pushnumber(L, to.z);
  lua_pushnumber(L, angle);
  return 7;
}

// 1211 SET_CAR_FORWARD_SPEED: the speed is the script's, which is not the
// car's own unit. The second wheel of a helicopter that is also a car is
// nudged, which is what the body did to keep the rotor where it belongs.
static int l_vehicles_setforwardspeed(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  float speed = (float)luaL_checknumber(L, 2) / GAME_SPEED_TO_CARAI_SPEED;
  vehicle->SetMoveSpeed(vehicle->GetForward() * speed);
  if (vehicle->IsRealHeli() && vehicle->IsCar())
    ((CAutomobile *)vehicle)->m_aWheelSpeed[1] = 0.22f;
  return 0;
}

// 1212 SET_AREA_VISIBLE: which half of the map streams. The debug line the
// body printed is kept.
static int l_world_setareavisible(lua_State *L) {
  int32 area = (int32)luaL_checkinteger(L, 1);
  debug("script: area %d -> %d\n", CGame::currArea, area);
  CGame::currArea = area;
  CStreaming::RemoveBuildingsNotInArea(area);
  return 0;
}

// 1213 SET_CUTSCENE_ANIM_TO_LOOP: the block of cutscene animation that plays
// round instead of stopping at its end.
static int l_cutscene_setanimtoloop(lua_State *L) {
  char key[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 1, key);
  CCutsceneMgr::SetCutsceneAnimToLoop(key);
  return 0;
}

// 1214 MARK_CAR_AS_CONVOY_CAR: belongs to the convoy a mission drives.
static int l_vehicles_markasconvoy(lua_State *L) {
  VehicleAt(L, 1)->bPartOfConvoy = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1215 RESET_HAVOC_CAUSED_BY_PLAYER: starts the tally of what he has wrecked
// over.
static int l_player_resethavoccaused(lua_State *L) {
  PlayerAt(L, 1)->m_nHavocLevel = 0;
  return 0;
}

// 1216 GET_HAVOC_CAUSED_BY_PLAYER: what that tally has reached.
static int l_player_gethavoccaused(lua_State *L) {
  lua_pushinteger(L, (int32)PlayerAt(L, 1)->m_nHavocLevel);
  return 1;
}

// 1217 CREATE_SCRIPT_ROADBLOCK: a barricade of cars across the line between
// two points.
static int l_script_createscriptroadblock(lua_State *L) {
  CVector from((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
               (float)luaL_checknumber(L, 3));
  CVector to((float)luaL_checknumber(L, 4), (float)luaL_checknumber(L, 5),
             (float)luaL_checknumber(L, 6));
  CRoadBlocks::RegisterScriptRoadBlock(from, to);
  return 0;
}

// 1218 CLEAR_ALL_SCRIPT_ROADBLOCKS: takes every barricade a script made away.
static int l_script_clearallscriptroadblocks(lua_State *L) {
  (void)L;
  CRoadBlocks::ClearScriptRoadBlocks();
  return 0;
}

// 1219 SET_CHAR_OBJ_WALK_TO_CHAR: walk to the other character, and the flag
// the mission reads (objectivePassed) starts over as false.
static int l_peds_setobjwalk(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CPed *target = PedAt(L, 2);
  ped->bScriptObjectiveCompleted = false;
  ped->SetObjective(OBJECTIVE_GOTO_CHAR_ON_FOOT_WALKING, target);
  return 0;
}

// 1221 GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS: an offset in the character's own
// frame, as world coordinates. It is his whole matrix, so a character sitting
// in a car answers in the car's frame.
static int l_peds_getoffsetfrominworldcoords(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector offset((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
                 (float)luaL_checknumber(L, 4));
  CVector result = Multiply3x3(ped->GetMatrix(), offset) + ped->GetPosition();
  lua_pushnumber(L, result.x);
  lua_pushnumber(L, result.y);
  lua_pushnumber(L, result.z);
  return 3;
}

// 1222 HAS_CHAR_BEEN_PHOTOGRAPHED: answers whether he has, and forgets it, so
// the question is true once per photograph.
static int l_peds_hasbeenphotographed(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  bool result = false;
  if (ped->bHasBeenPhotographed) {
    result = true;
    ped->bHasBeenPhotographed = false;
  }
  lua_pushboolean(L, result);
  return 1;
}

// 1223 SET_CHAR_OBJ_AIM_GUN_AT_CHAR: keep a gun pointed at the other one.
static int l_peds_setobjaimgun(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CPed *target = PedAt(L, 2);
  ped->bScriptObjectiveCompleted = false;
  ped->SetObjective(OBJECTIVE_AIM_GUN_AT, target);
  return 0;
}

// 1224 SWITCH_SECURITY_CAMERA: the black and white camera a shop or a bank
// watches through.
static int l_camera_switchsecurity(lua_State *L) {
  CSpecialFX::bVideoCam = luaL_checkinteger(L, 1) != 0;
  return 0;
}

// 1226 IS_PLAYER_IN_FLYING_VEHICLE: in a car at all, and that car is drawn as
// a helicopter or a plane.
static int l_player_isinflyingvehicle(lua_State *L) {
  CPed *ped = PlayerPedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle &&
                         (ped->m_pMyVehicle->GetVehicleAppearance() ==
                              VEHICLE_APPEARANCE_HELI ||
                          ped->m_pMyVehicle->GetVehicleAppearance() ==
                              VEHICLE_APPEARANCE_PLANE));
  return 1;
}

// 1231 ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD: a blip that only shows while the
// player is near, and the sprite it shows as. A z at or below the map floor
// means "the ground here", so the world is asked for the height.
static int l_radar_addshortrangespriteforcoord(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  int32 id =
      CRadar::SetShortRangeCoordBlip(BLIP_COORD, pos, 5, BLIP_DISPLAY_BOTH);
  CRadar::SetBlipSprite(id, (int32)luaL_checkinteger(L, 4));
  lua_pushinteger(L, id);
  return 1;
}

// 1232 ADD_MONEY_SPENT_ON_CLOTHES: the statistic, not the money.
static int l_stats_addmoneyspentonclothes(lua_State *L) {
  CStats::MoneySpentOnFashion((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1233 SET_HELI_ORIENTATION: the heading the helicopter holds, in degrees from
// north, wrapped the way the body wrapped it before handing it over.
static int l_vehicles_setorientation(lua_State *L) {
  CAutomobile *heli = (CAutomobile *)VehicleAt(L, 1);
  if (!heli->IsCar() || !heli->IsRealHeli())
    return luaL_error(L, "vehicles: handle %d is not a helicopter",
                      (int)luaL_checkinteger(L, 1));
  float angle = DEGTORAD((float)luaL_checknumber(L, 2) - 90.0f);
  while (angle < 0.0f)
    angle += TWOPI;
  while (angle > TWOPI)
    angle -= TWOPI;
  heli->SetHeliOrientation(angle);
  return 0;
}

// 1234 CLEAR_HELI_ORIENTATION: the helicopter aims itself again.
static int l_vehicles_clearorientation(lua_State *L) {
  CAutomobile *heli = (CAutomobile *)VehicleAt(L, 1);
  if (!heli->IsCar() || !heli->IsRealHeli())
    return luaL_error(L, "vehicles: handle %d is not a helicopter",
                      (int)luaL_checkinteger(L, 1));
  heli->ClearHeliOrientation();
  return 0;
}

// 1235 PLANE_GOTO_COORDS: the plane flies to the point at the speed the
// opcode's fourth argument names.
static int l_vehicles_planegotocoords(lua_State *L) {
  CAutomobile *plane = (CAutomobile *)VehicleAt(L, 1);
  if (!plane->IsCar() || !plane->IsRealPlane())
    return luaL_error(L, "vehicles: handle %d is not a plane",
                      (int)luaL_checkinteger(L, 1));
  plane->TellPlaneToGoToCoors(
      (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
      (float)luaL_checknumber(L, 4), (int32)luaL_checkinteger(L, 5));
  return 0;
}

// 1236 GET_NTH_CLOSEST_CAR_NODE: the nth car path node near a point, the
// script's own numbering (the first is one). A point with no node nearby
// answers the node at index -1, which is what the body handed over.
static int l_vehicles_getnthclosestnode(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  int32 nth = (int32)luaL_checkinteger(L, 4);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  CVector node =
      ThePaths.FindNodeCoorsForScript(ThePaths.FindNthNodeClosestToCoors(
          pos, 0, 999999.9f, true, true, nth - 1));
  lua_pushnumber(L, node.x);
  lua_pushnumber(L, node.y);
  lua_pushnumber(L, node.z);
  return 3;
}

// 1238 DRAW_WEAPONSHOP_CORONA: the glow on a weapon shop's door. The body's
// own arguments are kept as they are - the point, the size, which corona
// picture, the flare type and the three colours.
//
// The owner id was the address of the script that asked, and every direct call
// shares one here the way every command ran on one script object.
static int l_weapons_drawweaponshopcorona(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  float size = (float)luaL_checknumber(L, 4);
  int32 picture = (int32)luaL_checkinteger(L, 5);
  int32 flare = (int32)luaL_checkinteger(L, 6);
  int32 red = (int32)luaL_checkinteger(L, 7);
  int32 green = (int32)luaL_checkinteger(L, 8);
  int32 blue = (int32)luaL_checkinteger(L, 9);

  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  CCoronas::RegisterCorona((uint32)CmdOwner(L), red, green, blue, 255, pos,
                           size, 150.0f, picture, flare, 1, 0, 0, 0.0f, false,
                           0.2f);
  return 0;
}

// 1239 SET_ENABLE_RC_DETONATE_ON_CONTACT: the physics flag is the opposite of
// the argument, which is the way the body had it. The opcode is marked a
// condition, and the body never answered one, so it answers false.
static int l_script_setenablercdetonateoncontact(lua_State *L) {
  CVehicle::bDisableRemoteDetonationOnContact = luaL_checkinteger(L, 1) == 0;
  lua_pushboolean(L, false);
  return 1;
}

// 1240 FREEZE_CHAR_POSITION: the character holds where he is.
static int l_peds_freezeposition(lua_State *L) {
  PedAt(L, 1)->bIsFrozen = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1241 SET_CHAR_DROWNS_IN_WATER: whether water ends him.
static int l_peds_setdrownsinwater(lua_State *L) {
  PedAt(L, 1)->bDrownsInWater = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1242 SET_OBJECT_RECORDS_COLLISIONS: keep a list of what the object hit,
// which is what HAS_OBJECT_COLLIDED_WITH_ANYTHING reads.
static int l_objects_setrecordscollisions(lua_State *L) {
  ObjectAt(L, 1)->bUseCollisionRecords = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1243 HAS_OBJECT_COLLIDED_WITH_ANYTHING: whether that list has an entry.
static int l_objects_hascollidedwithanything(lua_State *L) {
  lua_pushboolean(L, ObjectAt(L, 1)->m_nCollisionRecords != 0);
  return 1;
}

// 1244 REMOVE_RC_BUGGY: blows up the player in focus's own remote control car.
static int l_script_removercbuggy(lua_State *L) {
  (void)L;
  CWorld::Players[CWorld::PlayerInFocus].BlowUpRCBuggy(false);
  return 0;
}

// 1246 GET_CHAR_ARMOUR: the armour he has, as the whole number the opcode's
// result slot held.
static int l_peds_getarmour(lua_State *L) {
  lua_pushinteger(L, (int32)PedAt(L, 1)->m_fArmour);
  return 1;
}

// 1248 SET_HELI_STABILISER: whether the helicopter levels itself out.
static int l_vehicles_setstabiliser(lua_State *L) {
  VehicleAt(L, 1)->bHeliMinimumTilt = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1249 SET_CAR_STRAIGHT_LINE_DISTANCE: how far off its line the car may drift
// before the autopilot corrects it.
static int l_vehicles_setstraightlinedistance(lua_State *L) {
  VehicleAt(L, 1)->AutoPilot.m_nSwitchDistance = (int32)luaL_checkinteger(L, 2);
  return 0;
}

// 1250 POP_CAR_BOOT: the boot springs open.
static int l_vehicles_popboot(lua_State *L) {
  CAutomobile *car = (CAutomobile *)VehicleAt(L, 1);
  if (!car->IsCar())
    return luaL_error(L, "vehicles: handle %d is not a car",
                      (int)luaL_checkinteger(L, 1));
  car->PopBoot();
  return 0;
}

// 1251 SHUT_PLAYER_UP: cuts the player's voice line short, or lets it finish.
// The flag is the body's second argument; the first names the player and is
// not read.
static int l_player_shutup(lua_State *L) {
  (void)luaL_checkinteger(L, 1);
  DMAudio.ShutUpPlayerTalking(!!luaL_checkinteger(L, 2));
  return 0;
}

// 1252 SET_PLAYER_MOOD: how he sounds, from the body's second and third
// arguments; the first names the player and is not read.
static int l_player_setmood(lua_State *L) {
  (void)luaL_checkinteger(L, 1);
  DMAudio.SetPlayersMood((int32)luaL_checkinteger(L, 2),
                         (int32)luaL_checkinteger(L, 3));
  return 0;
}

// 1253 REQUEST_COLLISION: the collision for the block at that point.
static int l_world_requestcollision(lua_State *L) {
  CVector2D pos;
  pos.x = (float)luaL_checknumber(L, 1);
  pos.y = (float)luaL_checknumber(L, 2);
  CColStore::RequestCollision(pos);
  return 0;
}

// 1254 LOCATE_OBJECT_2D and 1255 LOCATE_OBJECT_3D: whether the object is in
// the box around the point, and the debug marker when the script asked for
// one. The box's centre and half-size are the arguments; the last one is the
// flag that draws it.
//
// The engine's own CRunningScript::IsObjectInAreaAroundPoint reads ScriptParams
// and answers through the thread's condition flag, which a Lua call does not
// have, so the arithmetic is here. The marker's id is the same stand-in owner
// the rest of the port uses, which only decides which indicator a marker
// reuses.
static int l_objects_locate2d(lua_State *L) {
  CVector pos = ObjectAt(L, 1)->GetPosition();
  float x = (float)luaL_checknumber(L, 2);
  float y = (float)luaL_checknumber(L, 3);
  float dX = (float)luaL_checknumber(L, 4);
  float dY = (float)luaL_checknumber(L, 5);
  bool debugArea = luaL_checkinteger(L, 6) != 0;

  bool result =
      x - dX <= pos.x && x + dX >= pos.x && y - dY <= pos.y && y + dY >= pos.y;
  lua_pushboolean(L, result);
  if (debugArea)
    CTheScripts::HighlightImportantArea(CmdOwner(L), x - dX, y - dY, x + dX,
                                        y + dY, MAP_Z_LOW_LIMIT);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugSquare(x - dX, y - dY, x + dX, y + dY);
  return 1;
}

static int l_objects_locate3d(lua_State *L) {
  CVector pos = ObjectAt(L, 1)->GetPosition();
  float x = (float)luaL_checknumber(L, 2);
  float y = (float)luaL_checknumber(L, 3);
  float z = (float)luaL_checknumber(L, 4);
  float dX = (float)luaL_checknumber(L, 5);
  float dY = (float)luaL_checknumber(L, 6);
  float dZ = (float)luaL_checknumber(L, 7);
  bool debugArea = luaL_checkinteger(L, 8) != 0;

  bool result = x - dX <= pos.x && x + dX >= pos.x && y - dY <= pos.y &&
                y + dY >= pos.y && z - dZ <= pos.z && z + dZ >= pos.z;
  lua_pushboolean(L, result);
  if (debugArea)
    CTheScripts::HighlightImportantArea(CmdOwner(L), x - dX, y - dY, x + dX,
                                        y + dY, z);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugCube(x - dX, y - dY, z - dZ, x + dX, y + dY, z + dZ);
  return 1;
}

// 1256 IS_OBJECT_IN_WATER: whether the object is in the water, floating or
// sunk.
static int l_objects_isinwater(lua_State *L) {
  lua_pushboolean(L, ObjectAt(L, 1)->bIsInWater);
  return 1;
}

// 1258 IS_OBJECT_IN_AREA_2D and 1259 IS_OBJECT_IN_AREA_3D: whether the object
// is inside the box the script gave, which is two corners rather than a centre
// and a half-size, and in either order.
static int l_objects_isinarea2d(lua_State *L) {
  CVector pos = ObjectAt(L, 1)->GetPosition();
  float infX = (float)luaL_checknumber(L, 2);
  float infY = (float)luaL_checknumber(L, 3);
  float supX = (float)luaL_checknumber(L, 4);
  float supY = (float)luaL_checknumber(L, 5);
  bool debugArea = luaL_checkinteger(L, 6) != 0;

  if (infX > supX) {
    float tmp = infX;
    infX = supX;
    supX = tmp;
  }
  if (infY > supY) {
    float tmp = infY;
    infY = supY;
    supY = tmp;
  }

  bool result =
      infX <= pos.x && supX >= pos.x && infY <= pos.y && supY >= pos.y;
  lua_pushboolean(L, result);
  if (debugArea)
    CTheScripts::HighlightImportantArea(CmdOwner(L), infX, infY, supX, supY,
                                        MAP_Z_LOW_LIMIT);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugSquare(infX, infY, supX, supY);
  return 1;
}

static int l_objects_isinarea3d(lua_State *L) {
  CVector pos = ObjectAt(L, 1)->GetPosition();
  float infX = (float)luaL_checknumber(L, 2);
  float infY = (float)luaL_checknumber(L, 3);
  float infZ = (float)luaL_checknumber(L, 4);
  float supX = (float)luaL_checknumber(L, 5);
  float supY = (float)luaL_checknumber(L, 6);
  float supZ = (float)luaL_checknumber(L, 7);
  bool debugArea = luaL_checkinteger(L, 8) != 0;

  if (infZ > supZ) {
    float tmp = infZ;
    infZ = supZ;
    supZ = tmp;
  }
  if (infX > supX) {
    float tmp = infX;
    infX = supX;
    supX = tmp;
  }
  if (infY > supY) {
    float tmp = infY;
    infY = supY;
    supY = tmp;
  }

  bool result = infX <= pos.x && supX >= pos.x && infY <= pos.y &&
                supY >= pos.y && infZ <= pos.z && supZ >= pos.z;
  lua_pushboolean(L, result);
  if (debugArea)
    CTheScripts::HighlightImportantArea(CmdOwner(L), infX, infY, supX, supY,
                                        (infZ + supZ) / 2);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugCube(infX, infY, infZ, supX, supY, supZ);
  return 1;
}

// 1260 SET_CHAR_CROUCH: makes him duck, or stands him back up. The second
// argument is whether he crouches, the third how deep.
static int l_peds_setcrouch(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  if (luaL_checkinteger(L, 2)) {
    ped->bCrouchWhenShooting = true;
    ped->SetDuck((uint32)luaL_checkinteger(L, 3), true);
  } else {
    ped->ClearDuck(true);
    ped->bCrouchWhenShooting = false;
  }
  return 0;
}

// 1261 SET_ZONE_CIVILIAN_CAR_INFO: how many of each car class the traffic
// makes in every zone with this name, and how many of each boat class. The
// label names more than one zone, so they are all set.
static int l_vehicles_setzonecivilianinfo(lua_State *L) {
  char label[12];
  int16 carDensities[CCarCtrl::NUM_CAR_CLASSES] = {0};
  int16 boatDensities[CCarCtrl::NUM_BOAT_CLASSES] = {0};
  int32 values[1 + CCarCtrl::NUM_CAR_CLASSES + CCarCtrl::NUM_BOAT_CLASSES];
  int i;

  TextKey(L, 1, label);
  for (i = 0; i < 1 + CCarCtrl::NUM_CAR_CLASSES + CCarCtrl::NUM_BOAT_CLASSES;
       i++)
    values[i] = (int32)luaL_checkinteger(L, 2 + i);
  for (i = 0; i < CCarCtrl::NUM_CAR_CLASSES; i++)
    carDensities[i] = values[i + 1];
  for (i = 0; i < CCarCtrl::NUM_BOAT_CLASSES; i++)
    boatDensities[i] = values[i + 1 + CCarCtrl::NUM_CAR_CLASSES];

  int zone = CTheZones::FindZoneByLabelAndReturnIndex(label, ZONE_INFO);
  if (zone < 0) {
    debug("Couldn't find zone - %s\n", label);
    return 0;
  }
  while (zone >= 0) {
    CTheZones::SetZoneCivilianCarInfo(zone, values[0], carDensities,
                                      boatDensities);
    zone = CTheZones::FindNextZoneByLabelAndReturnIndex(label, ZONE_INFO);
  }
  return 0;
}

// 1262 REQUEST_ANIMATION: asks for the animation block the key names.
static int l_cutscene_requestanimation(lua_State *L) {
  char key[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 1, key);
  CStreaming::RequestAnim(CAnimManager::GetAnimationBlockIndex(key),
                          STREAMFLAGS_SCRIPTOWNED);
  return 0;
}

// 1263 HAS_ANIMATION_LOADED: whether that block is in memory yet.
static int l_cutscene_hasanimationloaded(lua_State *L) {
  char key[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 1, key);
  lua_pushboolean(L, CAnimManager::GetAnimationBlock(key)->isLoaded);
  return 1;
}

// 1264 REMOVE_ANIMATION: lets the block go again.
static int l_cutscene_removeanimation(lua_State *L) {
  char key[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 1, key);
  CStreaming::RemoveAnim(CAnimManager::GetAnimationBlockIndex(key));
  return 0;
}

// 1265 IS_CHAR_WAITING_FOR_WORLD_COLLISION: a character held still until the
// world around him has loaded.
static int l_peds_iswaitingforworldcollision(lua_State *L) {
  lua_pushboolean(L, PedAt(L, 1)->bIsStaticWaitingForCollision);
  return 1;
}

// 1266 IS_CAR_WAITING_FOR_WORLD_COLLISION: the same for a car.
static int l_vehicles_iswaitingforworldcollision(lua_State *L) {
  lua_pushboolean(L, VehicleAt(L, 1)->bIsStaticWaitingForCollision);
  return 1;
}

// 1267 IS_OBJECT_WAITING_FOR_WORLD_COLLISION: the same for an object.
static int l_objects_iswaitingforworldcollision(lua_State *L) {
  lua_pushboolean(L, ObjectAt(L, 1)->bIsStaticWaitingForCollision);
  return 1;
}

// 1268 SET_CHAR_SHUFFLE_INTO_DRIVERS_SEAT: he climbs over into the driver's
// seat from the passenger's.
static int l_peds_setshuffleintodriversseat(lua_State *L) {
  PedAt(L, 1)->PedShuffle();
  return 0;
}

// 1269 ATTACH_CHAR_TO_OBJECT: pins him to the object at an offset in its
// frame, with the opcode's own arguments for the rest: which bone, the
// rotation in degrees, and the weapon he holds while he hangs there.
static int l_objects_attachchar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CObject *object = ObjectAt(L, 2);
  CVector offset((float)luaL_checknumber(L, 3), (float)luaL_checknumber(L, 4),
                 (float)luaL_checknumber(L, 5));
  int32 bone = (int32)luaL_checkinteger(L, 6);
  float rotation = DEGTORAD((float)luaL_checknumber(L, 7));
  eWeaponType weapon = (eWeaponType)luaL_checkinteger(L, 8);
  ped->AttachPedToEntity(object, offset, bone, rotation, weapon);
  return 0;
}

// 1270 SET_CHAR_AS_PLAYER_FRIEND: the player's friends do not count against
// him. The body read the third argument, not the second.
static int l_player_setcharasfriend(lua_State *L) {
  PedAt(L, 1)->bIsPlayerFriend = luaL_checkinteger(L, 3) != 0;
  return 0;
}

// 1272 DISPLAY_NTH_ONSCREEN_COUNTER_WITH_STRING: one of the counters in the
// corner of the screen, with the text its key names under it. The counter's id
// is the first argument, the display type the second, the text's the third, the
// position on screen the fourth (from one), and the number to show the fifth.
static int l_script_displaynthonscreencounterwithstring(lua_State *L) {
  char onscreen_str[12];
  int32 var = (int32)luaL_checkinteger(L, 1);
  int32 counter = (int32)luaL_checkinteger(L, 2);
  int32 order = (int32)luaL_checkinteger(L, 3);
  TextKey(L, 4, onscreen_str);
  int32 value = (int32)luaL_optinteger(L, 5, 0);
  CUserDisplay::OnscnTimer.AddCounter(var, value, counter, onscreen_str,
                                      order - 1);
  return 0;
}

// 1273 ADD_SET_PIECE: a line of cars or barricades the mission places as one
// thing, as six corner pairs.
static int l_script_addsetpiece(lua_State *L) {
  CSetPieces::AddOne(
      (uint8)luaL_checkinteger(L, 1),
      CVector2D((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3)),
      CVector2D((float)luaL_checknumber(L, 4), (float)luaL_checknumber(L, 5)),
      CVector2D((float)luaL_checknumber(L, 6), (float)luaL_checknumber(L, 7)),
      CVector2D((float)luaL_checknumber(L, 8), (float)luaL_checknumber(L, 9)),
      CVector2D((float)luaL_checknumber(L, 10), (float)luaL_checknumber(L, 11)),
      CVector2D((float)luaL_checknumber(L, 12),
                (float)luaL_checknumber(L, 13)));
  return 0;
}

// 1274 SET_EXTRA_COLOURS: the sky takes on another time of day's colours. The
// index is the script's own, which starts at one.
static int l_script_setextracolours(lua_State *L) {
  CTimeCycle::StartExtraColour((int32)luaL_checkinteger(L, 1) - 1,
                               luaL_checkinteger(L, 2) != 0);
  return 0;
}

// 1275 CLEAR_EXTRA_COLOURS: back to the time of day's own colours.
static int l_script_clearextracolours(lua_State *L) {
  CTimeCycle::StopExtraColour((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1277 GET_WHEELIE_STATS: the wheelie and stoppie tallies and their distances,
// six results, and then the tallies start over.
static int l_stats_getwheeliestats(lua_State *L) {
  CPlayerInfo *info = PlayerAt(L, 1);
  lua_pushinteger(L, info->m_nLastTimeCarSpentOnTwoWheels);
  lua_pushnumber(L, info->m_nLastDistanceCarTravelledOnTwoWheels);
  lua_pushinteger(L, info->m_nLastTimeSpentOnWheelie);
  lua_pushnumber(L, info->m_nLastDistanceTravelledOnWheelie);
  lua_pushinteger(L, info->m_nLastTimeSpentOnStoppie);
  lua_pushnumber(L, info->m_nLastDistanceTravelledOnStoppie);
  info->m_nLastTimeCarSpentOnTwoWheels = 0;
  info->m_nLastDistanceCarTravelledOnTwoWheels = 0.0f;
  info->m_nLastTimeSpentOnWheelie = 0;
  info->m_nLastDistanceTravelledOnWheelie = 0.0f;
  info->m_nLastTimeSpentOnStoppie = 0;
  info->m_nLastDistanceTravelledOnStoppie = 0.0f;
  return 6;
}

// 1279 BURST_CAR_TYRE: one tyre goes. A bike's rear wheel is the car's third
// and fourth tyre, so those two are folded onto the first two before the
// burst.
static int l_vehicles_burst(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 tyre = (int32)luaL_checkinteger(L, 2);
  if (vehicle->IsBike()) {
    if (tyre == 2)
      tyre = 0;
    else if (tyre == 3)
      tyre = 1;
  }
  vehicle->BurstTyre(tyre, true);
  return 0;
}

// 1280 IS_CHAR_OBJ_NO_OBJ: he has nothing to do now and had nothing to do
// before, which is what a mission waits for to know he is free.
static int l_peds_isobjnoobj(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->m_prevObjective == OBJECTIVE_NONE &&
                         ped->m_objective == OBJECTIVE_NONE);
  return 1;
}

// 1281 IS_PLAYER_WEARING: whether the model he wears has the name the key
// gives. The key is folded to lower case, because the model names are.
static int l_player_iswearing(lua_State *L) {
  char key[12];
  CPlayerPed *ped = PlayerPedAt(L, 1);
  TextKey(L, 2, key);
  for (int i = 0; i < KEY_LENGTH_IN_SCRIPT; i++)
    key[i] = tolower(key[i]);
  lua_pushboolean(L, strcmp(key, CModelInfo::GetModelInfo(ped->GetModelIndex())
                                     ->GetModelName()) == 0);
  return 1;
}

// 1282 SET_PLAYER_CAN_DO_DRIVE_BY: whether he may fire from a car at all.
static int l_player_setcandodrive(lua_State *L) {
  PlayerAt(L, 1)->m_bDriveByAllowed = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1283 SET_CHAR_OBJ_SPRINT_TO_COORD: run to the point on the ground.
static int l_peds_setobjsprinttocoord(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector pos;
  pos.x = (float)luaL_checknumber(L, 2);
  pos.y = (float)luaL_checknumber(L, 3);
  pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  ped->bScriptObjectiveCompleted = false;
  ped->SetObjective(OBJECTIVE_SPRINT_TO_AREA, pos);
  return 0;
}

// 1284 CREATE_SWAT_ROPE: the rope the SWAT team comes down from a helicopter
// on.
static int l_script_createswatrope(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  CRopes::CreateRopeWithSwatComingDown(pos);
  return 0;
}

// 1287 SET_CAR_MODEL_COMPONENTS: which of the model's two optional parts the
// next car of it is built with. The body read the second and third arguments;
// the first names the model and is not read.
static int l_vehicles_setmodelcomponents(lua_State *L) {
  (void)luaL_checkinteger(L, 1);
  CVehicleModelInfo::SetComponentsToUse((int8)luaL_checkinteger(L, 2),
                                        (int8)luaL_checkinteger(L, 3));
  return 0;
}

// 1288 SWITCH_LIFT_CAMERA: the camera follows a lift.
static int l_camera_switchlift(lua_State *L) {
  CSpecialFX::bLiftCam = luaL_checkinteger(L, 1) != 0;
  return 0;
}

// 1289 CLOSE_ALL_CAR_DOORS: every door of the car shuts at once.
static int l_vehicles_closealldoors(lua_State *L) {
  CAutomobile *car = (CAutomobile *)VehicleAt(L, 1);
  if (!car->IsCar())
    return luaL_error(L, "vehicles: handle %d is not a car",
                      (int)luaL_checkinteger(L, 1));
  car->CloseAllDoors();
  return 0;
}

// 1290 GET_DISTANCE_BETWEEN_COORDS_2D: the length of the difference, ignoring
// the height. Cmd's name for it is Lua (core/cmd/1200_1299.lua); this is the
// module method, which is the body's own float arithmetic.
static int l_game_getdistancebetweencoords2d(lua_State *L) {
  float x1 = (float)luaL_checknumber(L, 1);
  float y1 = (float)luaL_checknumber(L, 2);
  float x2 = (float)luaL_checknumber(L, 3);
  float y2 = (float)luaL_checknumber(L, 4);
  lua_pushnumber(L, CVector2D(x1 - x2, y1 - y2).Magnitude());
  return 1;
}

// 1291 GET_DISTANCE_BETWEEN_COORDS_3D: the same with the height.
static int l_game_getdistancebetweencoords3d(lua_State *L) {
  float x1 = (float)luaL_checknumber(L, 1);
  float y1 = (float)luaL_checknumber(L, 2);
  float z1 = (float)luaL_checknumber(L, 3);
  float x2 = (float)luaL_checknumber(L, 4);
  float y2 = (float)luaL_checknumber(L, 5);
  float z2 = (float)luaL_checknumber(L, 6);
  lua_pushnumber(L, CVector(x1 - x2, y1 - y2, z1 - z2).Magnitude());
  return 1;
}

// 1292 POP_CAR_BOOT_USING_PHYSICS: the boot is thrown open by the physics of
// its own hinge.
static int l_vehicles_popbootusingphysics(lua_State *L) {
  CAutomobile *car = (CAutomobile *)VehicleAt(L, 1);
  if (!car->IsCar())
    return luaL_error(L, "vehicles: handle %d is not a car",
                      (int)luaL_checkinteger(L, 1));
  car->PopBootUsingPhysics();
  return 0;
}

// 1294 IS_CHAR_LEAVING_VEHICLE_TO_DIE: he is getting out of a car to fall
// over, which is how a mission's chase ends.
static int l_peds_isleavingvehicletodie(lua_State *L) {
  lua_pushboolean(L, PedAt(L, 1)->m_objective == OBJECTIVE_LEAVE_CAR_AND_DIE);
  return 1;
}

// 1295 SORT_OUT_OBJECT_COLLISION_WITH_CAR: tells the object which car it is
// standing against, so its collision is resolved against that one.
static int l_objects_sortoutcollisionwithcar(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  int32 handle = (int32)luaL_checkinteger(L, 2);
  object->m_pCollidingEntity =
      handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  return 0;
}

// 1297 IS_CHAR_WANDER_PATH_CLEAR: whether he can wander from where he is to
// the point without a wall in the way, within the radius.
static int l_peds_iswanderpathclear(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector to((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
             (float)luaL_checknumber(L, 4));
  lua_pushboolean(L,
                  CWorld::IsWanderPathClear(ped->GetPosition(), to,
                                            (float)luaL_checknumber(L, 5), 4));
  return 1;
}

// 1299 PRINT_HELP_FOREVER: the help line that stays until something takes it
// away.
static int l_messages_printhelpforever(lua_State *L) {
  CHud::SetHelpMessage(TheText.Get(luaL_checkstring(L, 1)), false, true);
  return 0;
}

// 1300 SET_CHAR_CAN_BE_DAMAGED_BY_MEMBERS_OF_GANG: one bit of his gang flags,
// selected by the gang number, says whether that gang may hurt him.
static int l_peds_setcanbedamagedbymembersofgang(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  uint8 flag = 1 << (uint8)luaL_checkinteger(L, 2);
  if (luaL_checkinteger(L, 3))
    ped->m_gangFlags |= flag;
  else
    ped->m_gangFlags &= ~flag;
  return 0;
}

// 1301 LOAD_AND_LAUNCH_MISSION_EXCLUSIVE: the case is an empty `return 0`,
// because loading a mission script and starting it is not ported. The method
// is here so the case can go; it does nothing, as the case did.
static int l_script_loadandlaunchmissionexclusive(lua_State *L) {
  (void)L;
  return 0;
}

// 1303 CREATE_LOCKED_PROPERTY_PICKUP: the icon a property puts on the map
// before it is bought.
static int l_pickups_createlockedproperty(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  char key[KEY_LENGTH_IN_SCRIPT];

  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y) + PICKUP_PLACEMENT_OFFSET;
  TextKey(L, 4, key);
  lua_pushinteger(L, CPickups::GenerateNewOne(pos, MI_PICKUP_PROPERTY,
                                              PICKUP_PROPERTY_LOCKED, 0, 0,
                                              false, key));
  return 1;
}

// 1304 CREATE_FORSALE_PROPERTY_PICKUP: the property that is for sale, with
// what it costs.
static int l_pickups_createforsaleproperty(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  int32 price = (int32)luaL_checkinteger(L, 4);
  char key[KEY_LENGTH_IN_SCRIPT];

  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y) + PICKUP_PLACEMENT_OFFSET;
  TextKey(L, 5, key);
  lua_pushinteger(L, CPickups::GenerateNewOne(pos, MI_PICKUP_PROPERTY_FORSALE,
                                              PICKUP_PROPERTY_FORSALE, price, 0,
                                              false, key));
  return 1;
}

// 1305 FREEZE_CAR_POSITION: the car holds where it is and nothing moves it.
static int l_vehicles_freezeposition(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  bool frozen = luaL_checkinteger(L, 2) != 0;
  vehicle->bIsFrozen = frozen;
  vehicle->bInfiniteMass = frozen;
  return 0;
}

// 1306 HAS_CHAR_BEEN_DAMAGED_BY_CHAR: whether the last thing that damaged him
// was the other character, or the car that other one is sitting in. A handle
// that names nothing answers no, which is the body's own fix; only the first
// handle being gone is logged.
static int l_peds_hasbeendamaged(lua_State *L) {
  CPed *ped = PedOrNil(L, 1);
  CPed *tested = PedOrNil(L, 2);
  bool result = false;

  if (ped) {
    if (ped->m_lastDamEntity) {
      if (tested && ped->m_lastDamEntity == tested)
        result = true;
      if (tested && tested->bInVehicle &&
          ped->m_lastDamEntity == tested->m_pMyVehicle)
        result = true;
    }
  } else
    debug("HAS_CHAR_BEEN_DAMAGED_BY_CHAR - First character doesn't exist\n");
  lua_pushboolean(L, result);
  return 1;
}

// 1313 IS_CHAR_DROWNING_IN_WATER: whether water is killing him now. A handle
// that names nothing answers no, as the body had it.
static int l_peds_isdrowninginwater(lua_State *L) {
  CPed *ped = PedOrNil(L, 1);
  lua_pushboolean(L, ped && ped->bIsDrowning);
  return 1;
}

// 1314 DISABLE_CUTSCENE_SHADOWS: the cutscene's shadows are drawn flat.
static int l_fx_disablecutsceneshadows(lua_State *L) {
  (void)L;
  CCutsceneMgr::DisableCutsceneShadows();
  return 0;
}

// 1315 HAS_GLASS_BEEN_SHATTERED_NEARBY: whether anything broke the glass at
// the point since the last time the mission asked.
static int l_script_hasglassbeenshatterednearby(lua_State *L) {
  lua_pushboolean(
      L, CGlass::HasGlassBeenShatteredAtCoors((float)luaL_checknumber(L, 1),
                                              (float)luaL_checknumber(L, 2),
                                              (float)luaL_checknumber(L, 3)));
  return 1;
}

// 1316 ATTACH_CUTSCENE_OBJECT_TO_BONE: hangs the first object on one bone of
// the second.
static int l_objects_attachcutscenetobone(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  CObject *attachTo = ObjectAt(L, 2);
  CCutsceneMgr::AttachObjectToBone(object, attachTo,
                                   (int32)luaL_checkinteger(L, 3));
  return 0;
}

// 1317 ATTACH_CUTSCENE_OBJECT_TO_COMPONENT: the same, on the named part of the
// other object's model.
static int l_objects_attachcutscenetocomponent(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  CObject *attachTo = ObjectAt(L, 2);
  char key[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 3, key);
  CCutsceneMgr::AttachObjectToFrame(object, attachTo, key);
  return 0;
}

// 1318 SET_CHAR_STAY_IN_CAR_WHEN_JACKED: he does not get out when someone
// pulls him out, which keeps a mission's driver in his seat.
static int l_peds_setstayincarwhenjacked(lua_State *L) {
  PedAt(L, 1)->bStayInCarOnJack = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1320 ADD_MONEY_SPENT_ON_WEAPONS: the statistic, not the money.
static int l_weapons_addmoneyspentonweapons(lua_State *L) {
  CStats::MoneySpentOnWeapons((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1321 ADD_MONEY_SPENT_ON_PROPERTY: the statistic.
static int l_stats_addmoneyspentonproperty(lua_State *L) {
  CStats::MoneySpentOnProperty((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1323 SET_CHAR_ANSWERING_MOBILE: he picks up his phone, or does not.
static int l_peds_setansweringmobile(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  if (luaL_checkinteger(L, 2))
    ped->SetAnswerMobile();
  else
    ped->ClearAnswerMobile();
  return 0;
}

// 1324 SET_PLAYER_DRUNKENNESS: how far the screen swims. At zero the blur is
// cleared rather than faded out.
static int l_player_setdrunkenness(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  ped->m_nDrunkenness = (int32)luaL_checkinteger(L, 2);
  ped->m_nFadeDrunkenness = 0;
  if (ped->m_nDrunkenness == 0)
    CMBlur::ClearDrunkBlur();
  return 0;
}

// 1329 ADD_STORES_KNOCKED_OFF: the statistic.
static int l_script_addstoresknockedoff(lua_State *L) {
  CStats::NumOfStoresKnockedOff((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1331 ADD_NUMBER_OF_ASSASSINATIONS: the statistic.
static int l_script_addnumberofassassinations(lua_State *L) {
  CStats::NumOfAssassinations((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1332 ADD_PIZZAS_DELIVERED: the statistic.
static int l_script_addpizzasdelivered(lua_State *L) {
  CStats::NumOfPizzasDelivered((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1334 ADD_ICE_CREAMS_SOLD: the statistic.
static int l_script_addicecreamssold(lua_State *L) {
  CStats::NumOfIceCreamSold((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1340 SET_CHAR_IN_PLAYERS_GROUP_CAN_FIGHT: whether the gang member in the
// player's group joins a fight. The flag is the opposite of the argument.
static int l_peds_setinplayersgroupcanfight(lua_State *L) {
  PedAt(L, 1)->bDontFight = !luaL_checkinteger(L, 2);
  return 0;
}

// 1341 CLEAR_CHAR_WAIT_STATE: he stops waiting and gets on with his objective.
static int l_peds_clearwaitstate(lua_State *L) {
  PedAt(L, 1)->ClearWaitState();
  return 0;
}

// 1342 GET_RANDOM_CAR_OF_TYPE_IN_AREA_NO_SAVE: one of the cars and bikes the
// traffic made inside the box, whose corners are the first four arguments. The
// fifth is the model the answer must be, or a negative number for any of them.
// The pool is swept from its last slot down, so the answer is the last match;
// there being none answers -1. It is not saved, because the car is the
// traffic's.
static int l_vehicles_getrandomoftypeinareanosave(lua_State *L) {
  CVehiclePool *pool = CPools::GetVehiclePool();
  float infX = (float)luaL_checknumber(L, 1);
  float infY = (float)luaL_checknumber(L, 2);
  float supX = (float)luaL_checknumber(L, 3);
  float supY = (float)luaL_checknumber(L, 4);
  int32 model = (int32)luaL_checkinteger(L, 5);
  int32 handle = -1;
  uint32 i = pool->GetSize();

  while (i--) {
    CVehicle *vehicle = pool->GetSlot(i);
    if (!vehicle)
      continue;
    if (vehicle->GetVehicleAppearance() != VEHICLE_APPEARANCE_CAR &&
        vehicle->GetVehicleAppearance() != VEHICLE_APPEARANCE_BIKE)
      continue;
    if (model != vehicle->GetModelIndex() && model >= 0)
      continue;
    if (vehicle->VehicleCreatedBy != RANDOM_VEHICLE)
      continue;
    if (!vehicle->IsWithinArea(infX, infY, supX, supY))
      continue;
    handle = pool->GetIndex(vehicle);
  }
  lua_pushinteger(L, handle);
  return 1;
}

// 1343 SET_CAN_BURST_CAR_TYRES: whether its tyres may be shot out. The flag
// is the opposite of the argument.
static int l_vehicles_setcanbursttyres(lua_State *L) {
  VehicleAt(L, 1)->bTyresDontBurst = !luaL_checkinteger(L, 2);
  return 0;
}

// 1344 SET_PLAYER_AUTO_AIM: whether his gun picks its own target.
static int l_player_setautoaim(lua_State *L) {
  PlayerPedAt(L, 1)->bDoomAim = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1345 FIRE_HUNTER_GUN: the hunter's own chaingun, once every 150 ms at most,
// fired from the barrel's position on the model.
static int l_fx_firehuntergun(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  if (CTimer::GetTimeInMilliseconds() > vehicle->m_nGunFiringTime + 150) {
    CWeapon gun(WEAPONTYPE_HELICANNON, 5000);
    CVector worldGunPos = (vehicle->GetMatrix() * vecHunterGunPos) +
                          (CTimer::GetTimeStep() * vehicle->m_vecMoveSpeed);
    gun.FireInstantHit(vehicle, &worldGunPos);
    gun.AddGunshell(vehicle, worldGunPos, CVector2D(0.f, 0.1f), 0.025f);
    DMAudio.PlayOneShot(vehicle->m_audioEntityId, SOUND_WEAPON_SHOT_FIRED, 0.f);
    vehicle->m_nGunFiringTime = CTimer::GetTimeInMilliseconds();
  }
  return 0;
}

// 1346 SET_PROPERTY_AS_OWNED: the property counts as bought.
static int l_script_setpropertyasowned(lua_State *L) {
  CStats::AddPropertyAsOwned((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1347 ADD_BLOOD_RING_KILLS: the statistic.
static int l_script_addbloodringkills(lua_State *L) {
  CStats::AddNumBloodRingKills((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1348 SET_LONGEST_TIME_IN_BLOOD_RING: the statistic.
static int l_script_setlongesttimeinbloodring(lua_State *L) {
  CStats::LongestTimeInBloodRing((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1349 REMOVE_EVERYTHING_FOR_HUGE_CUTSCENE: empties the world for a cutscene
// that needs all of it.
static int l_cutscene_removeeverythingforhuge(lua_State *L) {
  (void)L;
  CCutsceneMgr::RemoveEverythingFromTheWorldForTheBiggestFuckoffCutsceneEver();
  return 0;
}

// 1350 IS_PLAYER_TOUCHING_VEHICLE: whether the player has run into the car,
// or the car he is sitting in has.
static int l_player_istouchingvehicle(lua_State *L) {
  CPed *ped = PlayerPedAt(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  CPhysical *tested = ped;
  if (ped->bInVehicle && ped->m_pMyVehicle)
    tested = ped->m_pMyVehicle;
  lua_pushboolean(L, tested->GetHasCollidedWith(vehicle));
  return 1;
}

// 1352 CHECK_FOR_PED_MODEL_AROUND_PLAYER: whether any character of either
// model is inside the box around the player, the population's included.
static int l_player_checkforpedmodelaround(lua_State *L) {
  CPlayerInfo *info = PlayerAt(L, 1);
  CVector offset((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
                 (float)luaL_checknumber(L, 4));
  int32 model1 = (int32)luaL_checkinteger(L, 5);
  int32 model2 = (int32)luaL_checkinteger(L, 6);
  CVector d1 = info->GetPos() - offset;
  CVector d2 = info->GetPos() + offset;
  int i = CPools::GetPedPool()->GetSize();
  bool result = false;

  while (i--) {
    CPed *ped = CPools::GetPedPool()->GetSlot(i);
    if (!ped)
      continue;
    if (model1 != ped->GetModelIndex() && model2 != ped->GetModelIndex())
      continue;
    if (ped->IsWithinArea(d1.x, d1.y, d1.z, d2.x, d2.y, d2.z))
      result = true;
  }
  lua_pushboolean(L, result);
  return 1;
}

// 1353 CLEAR_CHAR_FOLLOW_PATH: lets go of the path he was walking, after
// putting him back in the state he was in before it.
static int l_peds_clearfollowpath(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  if (ped->GetPedState() == PED_FOLLOW_PATH) {
    ped->RestorePreviousState();
    ped->ClearFollowPath();
  }
  return 0;
}

// 1354 SET_CHAR_CAN_BE_SHOT_IN_VEHICLE: whether a bullet reaches him through
// the car.
static int l_peds_setcanbeshotinvehicle(lua_State *L) {
  PedAt(L, 1)->bCanBeShotInVehicle = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1355 ATTACH_CUTSCENE_OBJECT_TO_VEHICLE: hangs the object on the car's frame,
// so it moves with it.
static int l_objects_attachcutscenetovehicle(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  CCutsceneMgr::AttachObjectToParent(object, vehicle);
  return 0;
}

// 1356 LOAD_MISSION_TEXT: the game's GXT held a section per mission, and a
// mission loaded it before its own text was there. The language tables hold
// every key of the language at once, so there is nothing left to load and the
// command only has to accept its key.
static int l_messages_loadmission(lua_State *L) {
  char key[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 1, key);
  return 0;
}

// 1357 SET_TONIGHTS_EVENT: what is on at the arena tonight.
static int l_script_settonightsevent(lua_State *L) {
  CScrollBar::TonightsEvent = (int32)luaL_checkinteger(L, 1);
  return 0;
}

// 1358 CLEAR_CHAR_LAST_DAMAGE_ENTITY: forgets who hit him last, so the next
// HAS_CHAR_BEEN_DAMAGED_BY_* starts over. A handle that names nothing is
// logged and skipped, as the body had it.
static int l_peds_clearlastdamageentity(lua_State *L) {
  CPed *ped = PedOrNil(L, 1);
  if (ped)
    ped->m_lastDamEntity = nil;
  else
    debug("CLEAR_CHAR_LAST_DAMAGE_ENTITY - Character doesn't exist\n");
  return 0;
}

// 1360 FREEZE_OBJECT_POSITION: the object holds where it is and nothing moves
// it.
static int l_objects_freezeposition(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  bool frozen = luaL_checkinteger(L, 2) != 0;
  object->bIsFrozen = frozen;
  object->bInfiniteMass = frozen;
  return 0;
}

// 1361 SET_PLAYER_HAS_MET_DEBBIE_HARRY: the story flag.
static int l_player_sethasmetdebbieharry(lua_State *L) {
  CTheScripts::bPlayerHasMetDebbieHarry = luaL_checkinteger(L, 1) != 0;
  return 0;
}

// 1362 SET_RIOT_INTENSITY: how hard the city riots.
static int l_script_setriotintensity(lua_State *L) {
  CTheScripts::RiotIntensity = (uint8)luaL_checkinteger(L, 1);
  return 0;
}

// 1366 SET_UP_TAXI_SHORTCUT: two points, each with the radius that counts as
// reaching it, that a taxi drives between instead of the roads.
static int l_script_setuptaxishortcut(lua_State *L) {
  CGameLogic::SetUpShortCut(
      CVector((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3)),
      (float)luaL_checknumber(L, 4),
      CVector((float)luaL_checknumber(L, 5), (float)luaL_checknumber(L, 6),
              (float)luaL_checknumber(L, 7)),
      (float)luaL_checknumber(L, 8));
  return 0;
}

// 1367 CLEAR_TAXI_SHORTCUT: the taxi drives the roads again.
static int l_script_cleartaxishortcut(lua_State *L) {
  (void)L;
  CGameLogic::ClearShortCut();
  return 0;
}

// 1370 ADD_PORN_LEAFLET_TO_RUBBISH: the story flag the pamphlet mission sets.
static int l_script_addpornleaflettorubbish(lua_State *L) {
  CStats::PamphletMissionPassed = (int32)luaL_checkinteger(L, 1);
  return 0;
}

// 1371 CREATE_CLOTHES_PICKUP: the box of clothes on the street.
static int l_pickups_createclothes(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  int32 quantity = (int32)luaL_checkinteger(L, 4);

  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y) + PICKUP_PLACEMENT_OFFSET;
  lua_pushinteger(L, CPickups::GenerateNewOne(pos, MI_PICKUP_CLOTHES,
                                              PICKUP_ON_STREET, quantity));
  return 1;
}

// 1373 MAKE_PLAYER_FIRE_PROOF: fire does not touch him.
static int l_player_makefireproof(lua_State *L) {
  PlayerAt(L, 1)->m_bFireproof = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1374 INCREASE_PLAYER_MAX_HEALTH: the ceiling and his health both go up by
// the amount.
static int l_player_increasemaxhealth(lua_State *L) {
  CPlayerInfo *info = PlayerAt(L, 1);
  info->m_nMaxHealth += (int32)luaL_checkinteger(L, 2);
  info->m_pPed->m_fHealth = info->m_nMaxHealth;
  return 0;
}

// 1375 INCREASE_PLAYER_MAX_ARMOUR: the same for armour.
static int l_player_increasemaxarmour(lua_State *L) {
  CPlayerInfo *info = PlayerAt(L, 1);
  info->m_nMaxArmour += (int32)luaL_checkinteger(L, 2);
  info->m_pPed->m_fArmour = info->m_nMaxArmour;
  return 0;
}

// 1376 CREATE_RANDOM_CHAR_AS_DRIVER: puts one of the population in the
// driver's seat and hands it to the mission, which owns it from then on.
static int l_peds_createrandomasdriver(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  CPed *ped = CPopulation::AddPedInCar(vehicle, true);

  ped->CharCreatedBy = MISSION_CHAR;
  ped->bRespondsToThreats = false;
  ped->bAllowMedicsToReviveMe = false;
  ped->bIsPlayerFriend = false;
  if (vehicle->bIsBus)
    ped->bRenderPedInCar = false;
  ped->SetPosition(vehicle->GetPosition());
  ped->SetOrientation(0.0f, 0.0f, 0.0f);
  ped->SetPedState(PED_DRIVING);
  ped->m_pMyVehicle = vehicle;
  ped->m_pMyVehicle->RegisterReference((CEntity **)&ped->m_pMyVehicle);
  vehicle->pDriver = ped;
  vehicle->pDriver->RegisterReference((CEntity **)&vehicle->pDriver);
  ped->bInVehicle = true;
  vehicle->SetStatus(STATUS_PHYSICS);
  if (vehicle->m_vehType == VEHICLE_TYPE_BOAT)
    vehicle->AutoPilot.m_nCarMission = MISSION_CRUISE;
  vehicle->bEngineOn = true;
  vehicle->m_nZoneLevel =
      CTheZones::GetLevelFromPosition(&vehicle->GetPosition());
  CPopulation::ms_nTotalMissionPeds++;

  int32 handle = CPools::GetPedPool()->GetIndex(ped);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CHAR);
  lua_pushinteger(L, handle);
  return 1;
}

// 1377 CREATE_RANDOM_CHAR_AS_PASSENGER: the same for a passenger, in the seat
// the opcode names, or wherever there is room when it is negative.
static int l_peds_createrandomaspassenger(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 seat = (int32)luaL_checkinteger(L, 2);
  CPed *ped = CPopulation::AddPedInCar(vehicle, false);

  ped->CharCreatedBy = MISSION_CHAR;
  ped->bRespondsToThreats = false;
  ped->bAllowMedicsToReviveMe = false;
  ped->bIsPlayerFriend = false;
  if (vehicle->bIsBus)
    ped->bRenderPedInCar = false;
  ped->SetPosition(vehicle->GetPosition());
  ped->SetOrientation(0.0f, 0.0f, 0.0f);
  CPopulation::ms_nTotalMissionPeds++;
  vehicle->m_nZoneLevel =
      CTheZones::GetLevelFromPosition(&vehicle->GetPosition());
  if (seat >= 0)
    vehicle->AddPassenger(ped, seat);
  else
    vehicle->AddPassenger(ped);

  ped->m_pMyVehicle = vehicle;
  ped->m_pMyVehicle->RegisterReference((CEntity **)&ped->m_pMyVehicle);
  ped->bInVehicle = true;
  ped->SetPedState(PED_DRIVING);

  int32 handle = CPools::GetPedPool()->GetIndex(ped);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CHAR);
  lua_pushinteger(L, handle);
  return 1;
}

// 1378 SET_CHAR_IGNORE_THREATS_BEHIND_OBJECTS: he only fears what he can see.
static int l_peds_setignorethreatsbehindobjects(lua_State *L) {
  PedAt(L, 1)->bIgnoreThreatsBehindObjects = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1379 ENSURE_PLAYER_HAS_DRIVE_BY_WEAPON: while he is in a car, the
// submachine gun slot holds at least that much ammo, and is the one in his
// hand.
static int l_player_ensurehasdrivebyweapon(lua_State *L) {
  CPed *ped = PlayerPedAt(L, 1);
  int32 ammo = (int32)luaL_checkinteger(L, 2);

  if (ped->bInVehicle) {
    if (ped->GetWeapon(WEAPONSLOT_SUBMACHINEGUN).m_eWeaponType) {
      if (ped->GetWeapon(WEAPONSLOT_SUBMACHINEGUN).m_nAmmoTotal < ammo)
        ped->SetAmmo(ped->GetWeapon(WEAPONSLOT_SUBMACHINEGUN).m_eWeaponType,
                     ammo);
    } else {
      ped->GiveWeapon(WEAPONTYPE_UZI, ammo, true);
      if (ped->m_storedWeapon == WEAPONTYPE_UNIDENTIFIED)
        ped->m_storedWeapon = ped->GetWeapon()->m_eWeaponType;
      ped->SetCurrentWeapon(WEAPONTYPE_UZI);
    }
  }
  return 0;
}

// 1380 MAKE_HELI_COME_CRASHING_DOWN: the helicopter is treated as destroyed
// and falls.
static int l_vehicles_makecomecrashingdown(lua_State *L) {
  CAutomobile *heli = (CAutomobile *)VehicleAt(L, 1);
  if (!heli->IsCar() || !heli->IsRealHeli())
    return luaL_error(L, "vehicles: handle %d is not a helicopter",
                      (int)luaL_checkinteger(L, 1));
  heli->bHeliDestroyed = true;
  return 0;
}

// 1381 ADD_EXPLOSION_NO_SOUND: an explosion with no bang, which is what a
// script wants for a visual effect.
static int l_fx_addexplosionnosound(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  CExplosion::AddExplosion(nil, nil, (eExplosionType)luaL_checkinteger(L, 4),
                           pos, 0, false);
  return 0;
}

// 1382 SET_OBJECT_AREA_VISIBLE: which half of the map the object belongs to,
// which decides when it streams.
static int l_objects_setareavisible(lua_State *L) {
  ObjectAt(L, 1)->m_area = (int32)luaL_checkinteger(L, 2);
  return 0;
}

// 1384 SET_CHAR_NEVER_TARGETTED: nothing aims at him, ever.
static int l_peds_setnevertargetted(lua_State *L) {
  PedAt(L, 1)->bNeverEverTargetThisPed = luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1385 LOAD_UNCOMPRESSED_ANIM: a cutscene animation that is read without
// being unpacked first.
static int l_cutscene_loaduncompressedanim(lua_State *L) {
  char key[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 1, key);
  CCutsceneMgr::LoadAnimationUncompressed(key);
  return 0;
}

// 1386 WAS_CUTSCENE_SKIPPED: whether the player pressed the button that ends
// the cutscene early.
static int l_cutscene_wasskipped(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CCutsceneMgr::WasCutsceneSkipped());
  return 1;
}

// 1387 SET_CHAR_CROUCH_WHEN_THREATENED: he takes cover when something frightens
// him. The body only ever set the flag, so the opcode's second argument is not
// read.
static int l_peds_setcrouchwhenthreatened(lua_State *L) {
  PedAt(L, 1)->bCrouchWhenScared = true;
  return 0;
}

// 1388 IS_CHAR_IN_ANY_POLICE_VEHICLE: in a car that chases him, which the
// Predator does not count as.
static int l_peds_isinanypolicevehicle(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle && ped->m_pMyVehicle &&
                         ped->m_pMyVehicle->IsLawEnforcementVehicle() &&
                         ped->m_pMyVehicle->GetModelIndex() != MI_PREDATOR);
  return 1;
}

// 1389 DOES_CHAR_EXIST: whether the handle still names a character. A handle
// that names nothing, or no index at all, answers no.
static int l_peds_doesexist(lua_State *L) {
  lua_pushboolean(L, PedOrNil(L, 1) != nil);
  return 1;
}

// 1392 ADD_SHORT_RANGE_SPRITE_BLIP_FOR_CONTACT_POINT: the blip a phone call
// puts on the map, and its sprite. Cmd's name for it is Lua
// (core/cmd/1300_1399.lua); this is the module method behind it.
static int l_radar_addshortrangespriteforcontactpoint(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  int32 id =
      CRadar::SetShortRangeCoordBlip(BLIP_COORD, pos, 2, BLIP_DISPLAY_BOTH);
  CRadar::SetBlipSprite(id, (int32)luaL_checkinteger(L, 4));
  lua_pushinteger(L, id);
  return 1;
}

// 1393 IS_CHAR_STUCK: he has been trying to get somewhere and cannot.
static int l_peds_isstuck(lua_State *L) {
  lua_pushboolean(L, PedAt(L, 1)->m_nWaitState == WAITSTATE_STUCK);
  return 1;
}

// 1394 SET_ALL_TAXIS_HAVE_NITRO: every taxi in the city gets nitrous.
static int l_script_setalltaxishavenitro(lua_State *L) {
  CVehicle::bAllTaxisHaveNitro = luaL_checkinteger(L, 1) != 0;
  return 0;
}

// 1395 SET_CHAR_STOP_SHOOT_DONT_SEEK_ENTITY: he stops and fires instead of
// chasing what he is after, and his last state is cleared so he can start over.
static int l_peds_setstopshootdontseekentity(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  if (luaL_checkinteger(L, 2)) {
    ped->bKindaStayInSamePlace = true;
    ped->bStopAndShoot = true;
  } else {
    ped->bKindaStayInSamePlace = false;
    ped->bStopAndShoot = false;
  }
  ped->m_nLastPedState = PED_NONE;
  return 0;
}

// 1396 FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION: holds the car where it is
// and, while a mission is running, takes it out of the world so no collision
// is loaded for where it stands.
static int l_vehicles_freezepositionanddontloadcollision(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  if (luaL_checkinteger(L, 2)) {
    vehicle->bIsFrozen = true;
    vehicle->bInfiniteMass = true;
    if (CScriptThreads::CurrentIsMission()) {
      CWorld::Remove(vehicle);
      vehicle->bIsStaticWaitingForCollision = true;
      CWorld::Add(vehicle);
    }
  } else {
    vehicle->bIsFrozen = false;
    vehicle->bInfiniteMass = false;
  }
  return 0;
}

// 1219 IS_PICKUP_IN_ZONE: whether the pickup stands in the zone the label
// names. A handle that no longer names a pickup, or a label the zone table does
// not know, answers no instead of reading the pickup pool or the zone array at
// an index that is not there.
static int l_pickups_isinzone(lua_State *L) {
  int32 slot = CPickups::GetActualPickupIndex((int32)luaL_checkinteger(L, 1));
  char label[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 2, label);
  bool result = false;

  if (slot >= 0) {
    int16 zone = CTheZones::FindZoneByLabelAndReturnIndex(label, ZONE_DEFAULT);
    if (zone >= 0)
      result =
          CTheZones::PointLiesWithinZone(&CPickups::aPickUps[slot].m_vecPos,
                                         CTheZones::GetNavigationZone(zone));
  }
  lua_pushboolean(L, result);
  return 1;
}

// 1224 IS_CHAR_IN_FLYING_VEHICLE: in a car at all, and that car is drawn as a
// helicopter or a plane. The character version asks the character, not the
// player in focus.
static int l_peds_isinflyingvehicle(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle && ped->m_pMyVehicle &&
                         (ped->m_pMyVehicle->GetVehicleAppearance() ==
                              VEHICLE_APPEARANCE_HELI ||
                          ped->m_pMyVehicle->GetVehicleAppearance() ==
                              VEHICLE_APPEARANCE_PLANE));
  return 1;
}

// 1226 HAS_SONY_CD_BEEN_READ: one entry of the Sony CD table, which this build
// only ever zeroes. The table has one slot, so the script's index has to be
// that one.
static int l_script_hassonycdbeenread(lua_State *L) {
  int32 cd = (int32)luaL_checkinteger(L, 1);
  if (cd < 0 || cd >= (int32)ARRAY_SIZE(CStats::abSonyCDs))
    return luaL_error(L, "script: %d is not a Sony CD slot", cd);
  lua_pushboolean(L, CStats::abSonyCDs[cd]);
  return 1;
}

// 1227 GET_NUMBER_OF_SONY_CDS_READ: the entries of that table that are set,
// which is none of them in this build.
static int l_script_getnumberofsonycdsread(lua_State *L) {
  int32 count = 0;
  for (int i = 0; i < (int)ARRAY_SIZE(CStats::abSonyCDs); i++)
    if (CStats::abSonyCDs[i])
      count++;
  lua_pushinteger(L, count);
  return 1;
}

// 1228 ADD_SHORT_RANGE_BLIP_FOR_COORD_OLD: a short range coordinate blip, with
// the script's own colour and display flags. The colour is ignored by the
// radar, which keeps the coordinate blip purple.
static int l_radar_addshortrangeblipforcoordold(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  int32 id = CRadar::SetShortRangeCoordBlip(
      BLIP_COORD, pos, (uint32)luaL_checkinteger(L, 4),
      (eBlipDisplay)luaL_checkinteger(L, 5));
  lua_pushinteger(L, id);
  return 1;
}

// 1229 ADD_SHORT_RANGE_BLIP_FOR_COORD: the same blip without the script's
// flags, in the body's own colour and shown both as a blip and as a marker, at
// the scale the body gave it.
static int l_radar_addshortrangeblipforcoord(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  int32 id =
      CRadar::SetShortRangeCoordBlip(BLIP_COORD, pos, 5, BLIP_DISPLAY_BOTH);
  CRadar::ChangeBlipScale(id, 3);
  lua_pushinteger(L, id);
  return 1;
}

// 1236 GET_NTH_CLOSEST_CHAR_NODE: the nth character path node near a point, in
// the script's own numbering (the first is one). It is the car node command
// with the character path asked instead; a point with no node nearby answers
// three zeroes rather than reading the node array at -1.
static int l_peds_getnthclosestnode(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  int32 nth = (int32)luaL_checkinteger(L, 4);

  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  int32 node = ThePaths.FindNthNodeClosestToCoors(pos, PATH_PED, 999999.9f,
                                                  true, true, nth - 1);
  if (node < 0) {
    for (int i = 0; i < 3; i++)
      lua_pushnumber(L, 0.0f);
    return 3;
  }
  CVector coors = ThePaths.FindNodeCoorsForScript(node);
  lua_pushnumber(L, coors.x);
  lua_pushnumber(L, coors.y);
  lua_pushnumber(L, coors.z);
  return 3;
}

// 1244 HAS_PHOTOGRAPH_BEEN_TAKEN: answers whether the camera has been fired
// since the last time the script asked, and forgets it, so the question is true
// once per photograph.
static int l_script_hasphotographbeentaken(lua_State *L) {
  bool taken = CWeapon::bPhotographHasBeenTaken;
  CWeapon::bPhotographHasBeenTaken = false;
  lua_pushboolean(L, taken);
  return 1;
}

// 1246 SET_CHAR_ARMOUR: the armour the character wears, as the whole number the
// opcode's argument held.
static int l_peds_setarmour(lua_State *L) {
  PedAt(L, 1)->m_fArmour = (float)luaL_checkinteger(L, 2);
  return 0;
}

// 1256 SET_CHAR_OBJ_STEAL_ANY_CAR_EVEN_MISSION_CAR: he goes after any car, the
// mission's own included, which is the looser of the two steal objectives.
static int l_peds_setobjstealanycarevenmissioncar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  ped->bScriptObjectiveCompleted = false;
  ped->SetObjective(OBJECTIVE_STEAL_ANY_MISSION_CAR);
  return 0;
}

// 1270 DISPLAY_NTH_ONSCREEN_COUNTER: one of the counters in the corner of the
// screen, with no label of its own. The id is the first argument, the display
// type the second, the position on screen the third (from one), and the number
// to show the fourth.
static int l_script_displaynthonscreencounter(lua_State *L) {
  int32 var = (int32)luaL_checkinteger(L, 1);
  int32 counter = (int32)luaL_checkinteger(L, 2);
  int32 order = (int32)luaL_checkinteger(L, 3);
  int32 value = (int32)luaL_optinteger(L, 4, 0);
  CUserDisplay::OnscnTimer.AddCounter(var, value, counter, nil, order - 1);
  return 0;
}

// 1275 CLOSE_CAR_BOOT: shuts the trunk lid again, which is the boot door at
// zero open ratio, the call CloseAllDoors uses for the other doors. A missing
// lid is left alone.
static int l_vehicles_closeboot(lua_State *L) {
  CAutomobile *car = (CAutomobile *)VehicleAt(L, 1);
  if (!car->IsCar())
    return luaL_error(L, "vehicles: handle %d is not a car",
                      (int)luaL_checkinteger(L, 1));
  if (car->Damage.GetDoorStatus(DOOR_BOOT) != DOOR_STATUS_MISSING &&
      car->m_aCarNodes[CAR_BOOT])
    car->OpenDoor(CAR_BOOT, DOOR_BOOT, 0.0f);
  return 0;
}

// 1285 GET_NEAREST_TYRE_TO_POINT: which of the car's tyres is nearest to the
// point on the ground, in the car's own numbering.
static int l_vehicles_getnearesttopoint(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  lua_pushinteger(L,
                  vehicle->FindTyreNearestPoint((float)luaL_checknumber(L, 2),
                                                (float)luaL_checknumber(L, 3)));
  return 1;
}

// 1295 GET_MAX_WANTED_LEVEL: the wanted level ceiling the game holds, which is
// the number SET_MAX_WANTED_LEVEL set and not the player's current level.
static int l_game_getmaxwantedlevel(lua_State *L) {
  lua_pushinteger(L, CWanted::MaximumWantedLevel);
  return 1;
}

// 1297 PRINT_HELP_WITH_NUMBER: the help line the key names, with the number
// put into its placeholder.
static int l_messages_printhelpwithnumber(lua_State *L) {
  char key[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 1, key);
  CMessages::InsertNumberInString(TheText.Get(key),
                                  (int32)luaL_checkinteger(L, 2), -1, -1, -1,
                                  -1, -1, gUString);
  CHud::SetHelpMessage(gUString, false, false);
  return 0;
}

// 1299 PRINT_HELP_FOREVER_WITH_NUMBER: the same line, staying until something
// takes it away.
static int l_messages_printhelpforeverwithnumber(lua_State *L) {
  char key[KEY_LENGTH_IN_SCRIPT];
  TextKey(L, 1, key);
  CMessages::InsertNumberInString(TheText.Get(key),
                                  (int32)luaL_checkinteger(L, 2), -1, -1, -1,
                                  -1, -1, gUString);
  CHud::SetHelpMessage(gUString, false, true);
  return 0;
}

// The mission audio slots are one-based in the opcode and zero-based in the
// engine, and there are two of them.
static uint8 AudioSlot(lua_State *L, int index) {
  int32 slot = (int32)luaL_checkinteger(L, index);
  if (slot < 1 || slot > MISSION_AUDIO_SLOTS)
    luaL_error(L, "audio: %d is not a mission audio slot",
               (int)luaL_checkinteger(L, index));
  return (uint8)(slot - 1);
}

// 1302 IS_MISSION_AUDIO_PLAYING: whether the line in that slot is playing now.
static int l_audio_ismissionplaying(lua_State *L) {
  lua_pushboolean(L, DMAudio.IsMissionAudioSamplePlaying(AudioSlot(L, 1)) != 0);
  return 1;
}

// 1307 HAS_CHAR_BEEN_DAMAGED_BY_CAR: whether the last thing that damaged him
// was the car.
static int l_peds_hasbeendamagedbycar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  lua_pushboolean(L, ped->m_lastDamEntity == vehicle);
  return 1;
}

// 1308 HAS_CAR_BEEN_DAMAGED_BY_CHAR: whether the last thing that damaged the
// car was the character.
static int l_peds_hascarbeendamaged(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  CPed *ped = PedAt(L, 2);
  lua_pushboolean(L, vehicle->m_pLastDamageEntity == ped);
  return 1;
}

// 1309 HAS_CAR_BEEN_DAMAGED_BY_CAR: the same question with another car as the
// other party.
static int l_vehicles_hasbeendamaged(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  CVehicle *other = VehicleAt(L, 2);
  lua_pushboolean(L, vehicle->m_pLastDamageEntity == other);
  return 1;
}

// 1310 GET_RADIO_CHANNEL: the station the player's radio is on, which is the
// car's own station while he is in one and the last one played while he is not.
static int l_audio_getradiochannel(lua_State *L) {
  (void)L;
  lua_pushinteger(L, DMAudio.GetRadioInCar());
  return 1;
}

// 1312 IS_CAR_DROWNING_IN_WATER: whether water is killing its occupants now.
static int l_vehicles_isdrowninginwater(lua_State *L) {
  lua_pushboolean(L, VehicleAt(L, 1)->bIsDrowning);
  return 1;
}

// 1319 IS_MISSION_AUDIO_LOADING: whether the line in that slot has finished
// loading, which is the status the audio thread gives a ready slot.
static int l_audio_ismissionloading(lua_State *L) {
  lua_pushboolean(L,
                  DMAudio.GetMissionAudioLoadingStatus(AudioSlot(L, 1)) == 1);
  return 1;
}

// 1322 ADD_MONEY_SPENT_ON_AUTO_PAINTING: the statistic, not the money.
static int l_stats_addmoneyspentonautopainting(lua_State *L) {
  CStats::MoneySpentOnAutoPainting((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1325 GET_PLAYER_DRUNKENNESS: how far the screen swims for the player.
static int l_player_getdrunkenness(lua_State *L) {
  lua_pushinteger(L, PlayerPedAt(L, 1)->m_nDrunkenness);
  return 1;
}

// 1328 ADD_LOAN_SHARK_VISITS: the statistic.
static int l_script_addloansharkvisits(lua_State *L) {
  CStats::NumOfVisitsFromLoanSharks((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1330 ADD_MOVIE_STUNTS: the statistic.
static int l_script_addmoviestunts(lua_State *L) {
  CStats::NumOfMovieStunts((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1333 ADD_GARBAGE_PICKUPS: the statistic.
static int l_pickups_addgarbagepickups(lua_State *L) {
  CStats::NumOfGarbagePickups((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1335 SET_TOP_SHOOTING_RANGE_SCORE: the score keeps the better of what it has
// and the argument, as the body had it.
static int l_weapons_settopshootingrangescore(lua_State *L) {
  float score = (float)luaL_checkinteger(L, 1);
  if (score > CStats::TopShootingRangeScore)
    CStats::TopShootingRangeScore = score;
  return 0;
}

// 1336 ADD_SHOOTING_RANGE_RANK: the statistic.
static int l_weapons_addshootingrangerank(lua_State *L) {
  CStats::ShootingRank += (float)luaL_checkinteger(L, 1);
  return 0;
}

// 1351 IS_CHAR_TOUCHING_VEHICLE: whether the character has run into the car,
// or the car he is sitting in has.
static int l_peds_istouchingvehicle(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  CPhysical *tested = ped;
  if (ped->bInVehicle && ped->m_pMyVehicle)
    tested = ped->m_pMyVehicle;
  lua_pushboolean(L, tested->GetHasCollidedWith(vehicle));
  return 1;
}

// 1359 CLEAR_CAR_LAST_DAMAGE_ENTITY: forgets what hit the car last, so the next
// HAS_CAR_BEEN_DAMAGED_BY_* starts over.
static int l_vehicles_clearlastdamageentity(lua_State *L) {
  VehicleAt(L, 1)->m_pLastDamageEntity = nil;
  return 0;
}

// The angled area the two car commands ask about: one side is the line between
// the first two points, the other is that line turned a quarter turn and
// `length` long. The arithmetic is CRunningScript::IsPlayerInAngledBox's, which
// is how the engine checks this shape. The turned corners come back for the
// debug marker the script may have asked for.
static bool AngledAreaContains(CVector pos, float infX, float infY, float supX,
                               float supY, float length, bool b3D, float infZ,
                               float supZ, float *rotatedSupX,
                               float *rotatedSupY, float *rotatedInfX,
                               float *rotatedInfY) {
  float initAngle =
      CGeneral::GetRadianAngleBetweenPoints(infX, infY, supX, supY) + HALFPI;
  while (initAngle < 0.0f)
    initAngle += TWOPI;
  while (initAngle > TWOPI)
    initAngle -= TWOPI;

  *rotatedSupX = supX + length * Sin(initAngle);
  *rotatedSupY = supY - length * Cos(initAngle);
  *rotatedInfX = infX + length * Sin(initAngle);
  *rotatedInfY = infY - length * Cos(initAngle);

  float side1X = supX - infX;
  float side1Y = supY - infY;
  float side1Length = CVector2D(side1X, side1Y).Magnitude();
  float side2X = *rotatedInfX - infX;
  float side2Y = *rotatedInfY - infY;
  float side2Length = CVector2D(side2X, side2Y).Magnitude();

  float X = pos.x - infX;
  float Y = pos.y - infY;
  float positionAlongSide1 =
      X * side1X / side1Length + Y * side1Y / side1Length;
  if (positionAlongSide1 < 0.0f || positionAlongSide1 > side1Length)
    return false;
  float positionAlongSide2 =
      X * side2X / side2Length + Y * side2Y / side2Length;
  if (positionAlongSide2 < 0.0f || positionAlongSide2 > side2Length)
    return false;
  return !b3D || pos.z >= infZ && pos.z <= supZ;
}

// 1363 IS_CAR_IN_ANGLED_AREA_2D: whether the car is inside that area, ignoring
// the height.
static int l_vehicles_isinangledarea2d(lua_State *L) {
  CVector pos = VehicleAt(L, 1)->GetPosition();
  float infX = (float)luaL_checknumber(L, 2);
  float infY = (float)luaL_checknumber(L, 3);
  float supX = (float)luaL_checknumber(L, 4);
  float supY = (float)luaL_checknumber(L, 5);
  float length = (float)luaL_checknumber(L, 6);
  bool debugArea = luaL_checkinteger(L, 7) != 0;
  float rotatedSupX, rotatedSupY, rotatedInfX, rotatedInfY;

  bool result = AngledAreaContains(pos, infX, infY, supX, supY, length, false,
                                   0.0f, 0.0f, &rotatedSupX, &rotatedSupY,
                                   &rotatedInfX, &rotatedInfY);
  lua_pushboolean(L, result);
  if (debugArea)
    CTheScripts::HighlightImportantAngledArea(
        CmdOwner(L), infX, infY, supX, supY, rotatedSupX, rotatedSupY,
        rotatedInfX, rotatedInfY, MAP_Z_LOW_LIMIT);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugAngledSquare(infX, infY, supX, supY, rotatedSupX,
                                       rotatedSupY, rotatedInfX, rotatedInfY);
  return 1;
}

// 1364 IS_CAR_IN_ANGLED_AREA_3D: the same area with its two heights, which are
// given in either order.
static int l_vehicles_isinangledarea3d(lua_State *L) {
  CVector pos = VehicleAt(L, 1)->GetPosition();
  float infX = (float)luaL_checknumber(L, 2);
  float infY = (float)luaL_checknumber(L, 3);
  float infZ = (float)luaL_checknumber(L, 4);
  float supX = (float)luaL_checknumber(L, 5);
  float supY = (float)luaL_checknumber(L, 6);
  float supZ = (float)luaL_checknumber(L, 7);
  float length = (float)luaL_checknumber(L, 8);
  bool debugArea = luaL_checkinteger(L, 9) != 0;
  float rotatedSupX, rotatedSupY, rotatedInfX, rotatedInfY;

  if (infZ > supZ) {
    float tmp = infZ;
    infZ = supZ;
    supZ = tmp;
  }
  bool result = AngledAreaContains(pos, infX, infY, supX, supY, length, true,
                                   infZ, supZ, &rotatedSupX, &rotatedSupY,
                                   &rotatedInfX, &rotatedInfY);
  lua_pushboolean(L, result);
  if (debugArea)
    CTheScripts::HighlightImportantAngledArea(
        CmdOwner(L), infX, infY, supX, supY, rotatedSupX, rotatedSupY,
        rotatedInfX, rotatedInfY, (infZ + supZ) / 2);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugAngledCube(infX, infY, infZ, supX, supY, supZ,
                                     rotatedSupX, rotatedSupY, rotatedInfX,
                                     rotatedInfY);
  return 1;
}

// 1365 REMOVE_WEAPON_FROM_CHAR: takes the named weapon out of its slot,
// including the model he is holding when it is the one in his hand, and leaves
// the other slots alone.
static int l_peds_removeweapon(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  eWeaponType type = (eWeaponType)luaL_checkinteger(L, 2);

  if (type < 0 || type >= WEAPONTYPE_TOTALWEAPONS)
    return luaL_error(L, "peds: %d is not a weapon",
                      (int)luaL_checkinteger(L, 2));
  int32 slot = CWeaponInfo::GetWeaponInfo(type)->m_nWeaponSlot;
  if (slot >= 0 && ped->GetWeapon(slot).m_eWeaponType == type) {
    if (ped->m_currentWeapon == slot)
      ped->SetCurrentWeapon(WEAPONTYPE_UNARMED);
    ped->GetWeapon(slot).Shutdown();
  }
  return 0;
}

// 1369 GET_CLOSEST_WATER_NODE: the nearest node of the water paths, which are
// the car nodes the boats use. A point with no water node near it answers three
// zeroes rather than reading the node array at -1.
static int l_script_getclosestwaternode(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));

  int32 node = ThePaths.FindNodeClosestToCoors(pos, PATH_CAR, 999999.9f, true,
                                               true, false, true);
  if (node < 0) {
    for (int i = 0; i < 3; i++)
      lua_pushnumber(L, 0.0f);
    return 3;
  }
  CVector coors = ThePaths.FindNodeCoorsForScript(node);
  lua_pushnumber(L, coors.x);
  lua_pushnumber(L, coors.y);
  lua_pushnumber(L, coors.z);
  return 3;
}

// 1383 WAS_VEHICLE_EVER_POLICE: whether the car was made as a police vehicle,
// whatever it is now.
static int l_vehicles_waseverpolice(lua_State *L) {
  lua_pushboolean(L, VehicleAt(L, 1)->bCreatedAsPoliceVehicle);
  return 1;
}

// 1390 DOES_VEHICLE_EXIST: whether the handle still names a car. A handle that
// names nothing, or no index at all, answers no.
static int l_vehicles_doesexist(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  lua_pushboolean(L, handle >= 0 &&
                         CPools::GetVehiclePool()->GetAt(handle) != nil);
  return 1;
}

// 1391 ADD_SHORT_RANGE_BLIP_FOR_CONTACT_POINT: the blip a phone call puts on
// the map. It is the contact point type, shown both as a blip and as a marker,
// at the scale the body gave it.
static int l_radar_addshortrangeblipforcontactpoint(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  int32 id = CRadar::SetShortRangeCoordBlip(BLIP_CONTACT_POINT, pos, 2,
                                            BLIP_DISPLAY_BOTH);
  CRadar::ChangeBlipScale(id, 3);
  lua_pushinteger(L, id);
  return 1;
}

// 1397 FREEZE_CHAR_POSITION_AND_DONT_LOAD_COLLISION: holds him where he is and,
// while a mission is running, takes him out of the world so no collision is
// loaded for where he stands. It is the car command's body with a character.
static int l_peds_freezepositionanddontloadcollision(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  if (luaL_checkinteger(L, 2)) {
    ped->bIsFrozen = true;
    ped->bInfiniteMass = true;
    if (CScriptThreads::CurrentIsMission()) {
      CWorld::Remove(ped);
      ped->bIsStaticWaitingForCollision = true;
      CWorld::Add(ped);
    }
  } else {
    ped->bIsFrozen = false;
    ped->bInfiniteMass = false;
  }
  return 0;
}

// 1398 FREEZE_OBJECT_POSITION_AND_DONT_LOAD_COLLISION: the same for an object.
static int l_objects_freezepositionanddontloadcollision(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  if (luaL_checkinteger(L, 2)) {
    object->bIsFrozen = true;
    object->bInfiniteMass = true;
    if (CScriptThreads::CurrentIsMission()) {
      CWorld::Remove(object);
      object->bIsStaticWaitingForCollision = true;
      CWorld::Add(object);
    }
  } else {
    object->bIsFrozen = false;
    object->bInfiniteMass = false;
  }
  return 0;
}

// 1399 SET_FADE_AND_JUMPCUT_AFTER_RC_EXPLOSION: whether the camera fades out
// and jumps back to the player when the remote control car is destroyed. It is
// the flag the player's remote mode reads when the car is gone.
static int l_fx_setfadeandjumpcutafterrcexplosion(lua_State *L) {
  CWorld::Players[CWorld::PlayerInFocus].field_D6 =
      luaL_checkinteger(L, 1) != 0;
  return 0;
}

void OpenCmdExports5(lua_State *L) {
  AddCmdExport(L, "peds", "getWeaponInSlot", l_peds_getweaponinslot);
  AddCmdExport(L, "script", "getClosestStraightRoad",
               l_script_getcloseststraightroad);
  AddCmdExport(L, "vehicles", "setForwardSpeed", l_vehicles_setforwardspeed);
  AddCmdExport(L, "world", "setAreaVisible", l_world_setareavisible);
  AddCmdExport(L, "cutscene", "setAnimToLoop", l_cutscene_setanimtoloop);
  AddCmdExport(L, "vehicles", "markAsConvoy", l_vehicles_markasconvoy);
  AddCmdExport(L, "player", "resetHavocCaused", l_player_resethavoccaused);
  AddCmdExport(L, "player", "getHavocCaused", l_player_gethavoccaused);
  AddCmdExport(L, "script", "createScriptRoadblock",
               l_script_createscriptroadblock);
  AddCmdExport(L, "script", "clearAllScriptRoadblocks",
               l_script_clearallscriptroadblocks);
  AddCmdExport(L, "peds", "setObjWalk", l_peds_setobjwalk);
  AddCmdExport(L, "peds", "getOffsetFromInWorldCoords",
               l_peds_getoffsetfrominworldcoords);
  AddCmdExport(L, "peds", "hasBeenPhotographed", l_peds_hasbeenphotographed);
  AddCmdExport(L, "peds", "setObjAimGun", l_peds_setobjaimgun);
  AddCmdExport(L, "camera", "switchSecurity", l_camera_switchsecurity);
  AddCmdExport(L, "player", "isInFlyingVehicle", l_player_isinflyingvehicle);
  AddCmdExport(L, "radar", "addShortRangeSpriteForCoord",
               l_radar_addshortrangespriteforcoord);
  AddCmdExport(L, "stats", "addMoneySpentOnClothes",
               l_stats_addmoneyspentonclothes);
  AddCmdExport(L, "vehicles", "setOrientation", l_vehicles_setorientation);
  AddCmdExport(L, "vehicles", "clearOrientation", l_vehicles_clearorientation);
  AddCmdExport(L, "vehicles", "planeGotoCoords", l_vehicles_planegotocoords);
  AddCmdExport(L, "vehicles", "getNthClosestNode",
               l_vehicles_getnthclosestnode);
  AddCmdExport(L, "weapons", "drawWeaponshopCorona",
               l_weapons_drawweaponshopcorona);
  AddCmdExport(L, "script", "setEnableRcDetonateOnContact",
               l_script_setenablercdetonateoncontact);
  AddCmdExport(L, "peds", "freezePosition", l_peds_freezeposition);
  AddCmdExport(L, "peds", "setDrownsInWater", l_peds_setdrownsinwater);
  AddCmdExport(L, "objects", "setRecordsCollisions",
               l_objects_setrecordscollisions);
  AddCmdExport(L, "objects", "hasCollidedWithAnything",
               l_objects_hascollidedwithanything);
  AddCmdExport(L, "script", "removeRcBuggy", l_script_removercbuggy);
  AddCmdExport(L, "peds", "getArmour", l_peds_getarmour);
  AddCmdExport(L, "vehicles", "setStabiliser", l_vehicles_setstabiliser);
  AddCmdExport(L, "vehicles", "setStraightLineDistance",
               l_vehicles_setstraightlinedistance);
  AddCmdExport(L, "vehicles", "popBoot", l_vehicles_popboot);
  AddCmdExport(L, "player", "shutUp", l_player_shutup);
  AddCmdExport(L, "player", "setMood", l_player_setmood);
  AddCmdExport(L, "world", "requestCollision", l_world_requestcollision);
  AddCmdExport(L, "objects", "locate2d", l_objects_locate2d);
  AddCmdExport(L, "objects", "locate3d", l_objects_locate3d);
  AddCmdExport(L, "objects", "isInWater", l_objects_isinwater);
  AddCmdExport(L, "objects", "isInArea2d", l_objects_isinarea2d);
  AddCmdExport(L, "objects", "isInArea3d", l_objects_isinarea3d);
  AddCmdExport(L, "peds", "setCrouch", l_peds_setcrouch);
  AddCmdExport(L, "vehicles", "setZoneCivilianInfo",
               l_vehicles_setzonecivilianinfo);
  AddCmdExport(L, "cutscene", "requestAnimation", l_cutscene_requestanimation);
  AddCmdExport(L, "cutscene", "hasAnimationLoaded",
               l_cutscene_hasanimationloaded);
  AddCmdExport(L, "cutscene", "removeAnimation", l_cutscene_removeanimation);
  AddCmdExport(L, "peds", "isWaitingForWorldCollision",
               l_peds_iswaitingforworldcollision);
  AddCmdExport(L, "vehicles", "isWaitingForWorldCollision",
               l_vehicles_iswaitingforworldcollision);
  AddCmdExport(L, "objects", "isWaitingForWorldCollision",
               l_objects_iswaitingforworldcollision);
  AddCmdExport(L, "peds", "setShuffleIntoDriversSeat",
               l_peds_setshuffleintodriversseat);
  AddCmdExport(L, "objects", "attachChar", l_objects_attachchar);
  AddCmdExport(L, "player", "setCharAsFriend", l_player_setcharasfriend);
  AddCmdExport(L, "script", "displayNthOnscreenCounterWithString",
               l_script_displaynthonscreencounterwithstring);
  AddCmdExport(L, "script", "addSetPiece", l_script_addsetpiece);
  AddCmdExport(L, "script", "setExtraColours", l_script_setextracolours);
  AddCmdExport(L, "script", "clearExtraColours", l_script_clearextracolours);
  AddCmdExport(L, "stats", "getWheelieStats", l_stats_getwheeliestats);
  AddCmdExport(L, "vehicles", "burst", l_vehicles_burst);
  AddCmdExport(L, "peds", "isObjNoObj", l_peds_isobjnoobj);
  AddCmdExport(L, "player", "isWearing", l_player_iswearing);
  AddCmdExport(L, "player", "setCanDoDrive", l_player_setcandodrive);
  AddCmdExport(L, "peds", "setObjSprintToCoord", l_peds_setobjsprinttocoord);
  AddCmdExport(L, "script", "createSwatRope", l_script_createswatrope);
  AddCmdExport(L, "vehicles", "setModelComponents",
               l_vehicles_setmodelcomponents);
  AddCmdExport(L, "camera", "switchLift", l_camera_switchlift);
  AddCmdExport(L, "vehicles", "closeAllDoors", l_vehicles_closealldoors);
  AddCmdExport(L, "game", "getDistanceBetweenCoords2d",
               l_game_getdistancebetweencoords2d);
  AddCmdExport(L, "game", "getDistanceBetweenCoords3d",
               l_game_getdistancebetweencoords3d);
  AddCmdExport(L, "vehicles", "popBootUsingPhysics",
               l_vehicles_popbootusingphysics);
  AddCmdExport(L, "peds", "isLeavingVehicleToDie",
               l_peds_isleavingvehicletodie);
  AddCmdExport(L, "objects", "sortOutCollisionWithCar",
               l_objects_sortoutcollisionwithcar);
  AddCmdExport(L, "peds", "isWanderPathClear", l_peds_iswanderpathclear);
  AddCmdExport(L, "messages", "printHelpForever", l_messages_printhelpforever);
  AddCmdExport(L, "peds", "setCanBeDamagedByMembersOfGang",
               l_peds_setcanbedamagedbymembersofgang);
  AddCmdExport(L, "script", "loadAndLaunchMissionExclusive",
               l_script_loadandlaunchmissionexclusive);
  AddCmdExport(L, "pickups", "createLockedProperty",
               l_pickups_createlockedproperty);
  AddCmdExport(L, "pickups", "createForsaleProperty",
               l_pickups_createforsaleproperty);
  AddCmdExport(L, "vehicles", "freezePosition", l_vehicles_freezeposition);
  AddCmdExport(L, "peds", "hasBeenDamaged", l_peds_hasbeendamaged);
  AddCmdExport(L, "peds", "isDrowningInWater", l_peds_isdrowninginwater);
  AddCmdExport(L, "fx", "disableCutsceneShadows", l_fx_disablecutsceneshadows);
  AddCmdExport(L, "script", "hasGlassBeenShatteredNearby",
               l_script_hasglassbeenshatterednearby);
  AddCmdExport(L, "objects", "attachCutsceneToBone",
               l_objects_attachcutscenetobone);
  AddCmdExport(L, "objects", "attachCutsceneToComponent",
               l_objects_attachcutscenetocomponent);
  AddCmdExport(L, "peds", "setStayInCarWhenJacked",
               l_peds_setstayincarwhenjacked);
  AddCmdExport(L, "weapons", "addMoneySpentOnWeapons",
               l_weapons_addmoneyspentonweapons);
  AddCmdExport(L, "stats", "addMoneySpentOnProperty",
               l_stats_addmoneyspentonproperty);
  AddCmdExport(L, "peds", "setAnsweringMobile", l_peds_setansweringmobile);
  AddCmdExport(L, "player", "setDrunkenness", l_player_setdrunkenness);
  AddCmdExport(L, "script", "addStoresKnockedOff",
               l_script_addstoresknockedoff);
  AddCmdExport(L, "script", "addNumberOfAssassinations",
               l_script_addnumberofassassinations);
  AddCmdExport(L, "script", "addPizzasDelivered", l_script_addpizzasdelivered);
  AddCmdExport(L, "script", "addIceCreamsSold", l_script_addicecreamssold);
  AddCmdExport(L, "peds", "setInPlayersGroupCanFight",
               l_peds_setinplayersgroupcanfight);
  AddCmdExport(L, "peds", "clearWaitState", l_peds_clearwaitstate);
  AddCmdExport(L, "vehicles", "getRandomOfTypeInAreaNoSave",
               l_vehicles_getrandomoftypeinareanosave);
  AddCmdExport(L, "vehicles", "setCanBurstTyres", l_vehicles_setcanbursttyres);
  AddCmdExport(L, "player", "setAutoAim", l_player_setautoaim);
  AddCmdExport(L, "fx", "fireHunterGun", l_fx_firehuntergun);
  AddCmdExport(L, "script", "setPropertyAsOwned", l_script_setpropertyasowned);
  AddCmdExport(L, "script", "addBloodRingKills", l_script_addbloodringkills);
  AddCmdExport(L, "script", "setLongestTimeInBloodRing",
               l_script_setlongesttimeinbloodring);
  AddCmdExport(L, "cutscene", "removeEverythingForHuge",
               l_cutscene_removeeverythingforhuge);
  AddCmdExport(L, "player", "isTouchingVehicle", l_player_istouchingvehicle);
  AddCmdExport(L, "player", "checkForPedModelAround",
               l_player_checkforpedmodelaround);
  AddCmdExport(L, "peds", "clearFollowPath", l_peds_clearfollowpath);
  AddCmdExport(L, "peds", "setCanBeShotInVehicle",
               l_peds_setcanbeshotinvehicle);
  AddCmdExport(L, "objects", "attachCutsceneToVehicle",
               l_objects_attachcutscenetovehicle);
  AddCmdExport(L, "messages", "loadMission", l_messages_loadmission);
  AddCmdExport(L, "script", "setTonightsEvent", l_script_settonightsevent);
  AddCmdExport(L, "peds", "clearLastDamageEntity",
               l_peds_clearlastdamageentity);
  AddCmdExport(L, "objects", "freezePosition", l_objects_freezeposition);
  AddCmdExport(L, "player", "setHasMetDebbieHarry",
               l_player_sethasmetdebbieharry);
  AddCmdExport(L, "script", "setRiotIntensity", l_script_setriotintensity);
  AddCmdExport(L, "script", "setUpTaxiShortcut", l_script_setuptaxishortcut);
  AddCmdExport(L, "script", "clearTaxiShortcut", l_script_cleartaxishortcut);
  AddCmdExport(L, "script", "addPornLeafletToRubbish",
               l_script_addpornleaflettorubbish);
  AddCmdExport(L, "pickups", "createClothes", l_pickups_createclothes);
  AddCmdExport(L, "player", "makeFireProof", l_player_makefireproof);
  AddCmdExport(L, "player", "increaseMaxHealth", l_player_increasemaxhealth);
  AddCmdExport(L, "player", "increaseMaxArmour", l_player_increasemaxarmour);
  AddCmdExport(L, "peds", "createRandomAsDriver", l_peds_createrandomasdriver);
  AddCmdExport(L, "peds", "createRandomAsPassenger",
               l_peds_createrandomaspassenger);
  AddCmdExport(L, "peds", "setIgnoreThreatsBehindObjects",
               l_peds_setignorethreatsbehindobjects);
  AddCmdExport(L, "player", "ensureHasDriveByWeapon",
               l_player_ensurehasdrivebyweapon);
  AddCmdExport(L, "vehicles", "makeComeCrashingDown",
               l_vehicles_makecomecrashingdown);
  AddCmdExport(L, "fx", "addExplosionNoSound", l_fx_addexplosionnosound);
  AddCmdExport(L, "objects", "setAreaVisible", l_objects_setareavisible);
  AddCmdExport(L, "peds", "setNeverTargetted", l_peds_setnevertargetted);
  AddCmdExport(L, "cutscene", "loadUncompressedAnim",
               l_cutscene_loaduncompressedanim);
  AddCmdExport(L, "cutscene", "wasSkipped", l_cutscene_wasskipped);
  AddCmdExport(L, "peds", "setCrouchWhenThreatened",
               l_peds_setcrouchwhenthreatened);
  AddCmdExport(L, "peds", "isInAnyPoliceVehicle", l_peds_isinanypolicevehicle);
  AddCmdExport(L, "peds", "doesExist", l_peds_doesexist);
  AddCmdExport(L, "radar", "addShortRangeSpriteForContactPoint",
               l_radar_addshortrangespriteforcontactpoint);
  AddCmdExport(L, "peds", "isStuck", l_peds_isstuck);
  AddCmdExport(L, "script", "setAllTaxisHaveNitro",
               l_script_setalltaxishavenitro);
  AddCmdExport(L, "peds", "setStopShootDontSeekEntity",
               l_peds_setstopshootdontseekentity);
  AddCmdExport(L, "vehicles", "freezePositionAndDontLoadCollision",
               l_vehicles_freezepositionanddontloadcollision);

  // The commands that had no case in this build, in id order. Their bodies
  // were commented out of Script7.cpp, so nothing here had a method yet.
  AddCmdExport(L, "pickups", "isInZone", l_pickups_isinzone);
  AddCmdExport(L, "peds", "isInFlyingVehicle", l_peds_isinflyingvehicle);
  AddCmdExport(L, "script", "hasSonyCdBeenRead", l_script_hassonycdbeenread);
  AddCmdExport(L, "script", "getNumberOfSonyCdsRead",
               l_script_getnumberofsonycdsread);
  AddCmdExport(L, "radar", "addShortRangeForCoordOld",
               l_radar_addshortrangeblipforcoordold);
  AddCmdExport(L, "radar", "addShortRangeForCoord",
               l_radar_addshortrangeblipforcoord);
  AddCmdExport(L, "peds", "getNthClosestNode", l_peds_getnthclosestnode);
  AddCmdExport(L, "script", "hasPhotographBeenTaken",
               l_script_hasphotographbeentaken);
  AddCmdExport(L, "peds", "setArmour", l_peds_setarmour);
  AddCmdExport(L, "peds", "setObjStealAnyCarEvenMissionCar",
               l_peds_setobjstealanycarevenmissioncar);
  AddCmdExport(L, "script", "displayNthOnscreenCounter",
               l_script_displaynthonscreencounter);
  AddCmdExport(L, "vehicles", "closeBoot", l_vehicles_closeboot);
  AddCmdExport(L, "vehicles", "getNearestToPoint",
               l_vehicles_getnearesttopoint);
  AddCmdExport(L, "game", "getMaxWantedLevel", l_game_getmaxwantedlevel);
  AddCmdExport(L, "messages", "printHelpWithNumber",
               l_messages_printhelpwithnumber);
  AddCmdExport(L, "messages", "printHelpForeverWithNumber",
               l_messages_printhelpforeverwithnumber);
  AddCmdExport(L, "audio", "isMissionPlaying", l_audio_ismissionplaying);
  AddCmdExport(L, "peds", "hasBeenDamagedByCar", l_peds_hasbeendamagedbycar);
  AddCmdExport(L, "peds", "hasCarBeenDamaged", l_peds_hascarbeendamaged);
  AddCmdExport(L, "vehicles", "hasBeenDamaged", l_vehicles_hasbeendamaged);
  AddCmdExport(L, "audio", "getRadioChannel", l_audio_getradiochannel);
  AddCmdExport(L, "vehicles", "isDrowningInWater",
               l_vehicles_isdrowninginwater);
  AddCmdExport(L, "audio", "isMissionLoading", l_audio_ismissionloading);
  AddCmdExport(L, "stats", "addMoneySpentOnAutoPainting",
               l_stats_addmoneyspentonautopainting);
  AddCmdExport(L, "player", "getDrunkenness", l_player_getdrunkenness);
  AddCmdExport(L, "script", "addLoanSharkVisits", l_script_addloansharkvisits);
  AddCmdExport(L, "script", "addMovieStunts", l_script_addmoviestunts);
  AddCmdExport(L, "pickups", "addGarbagePickups", l_pickups_addgarbagepickups);
  AddCmdExport(L, "weapons", "setTopShootingRangeScore",
               l_weapons_settopshootingrangescore);
  AddCmdExport(L, "weapons", "addShootingRangeRank",
               l_weapons_addshootingrangerank);
  AddCmdExport(L, "peds", "isTouchingVehicle", l_peds_istouchingvehicle);
  AddCmdExport(L, "vehicles", "clearLastDamageEntity",
               l_vehicles_clearlastdamageentity);
  AddCmdExport(L, "vehicles", "isInAngledArea2d", l_vehicles_isinangledarea2d);
  AddCmdExport(L, "vehicles", "isInAngledArea3d", l_vehicles_isinangledarea3d);
  AddCmdExport(L, "peds", "removeWeapon", l_peds_removeweapon);
  AddCmdExport(L, "script", "getClosestWaterNode",
               l_script_getclosestwaternode);
  AddCmdExport(L, "vehicles", "wasEverPolice", l_vehicles_waseverpolice);
  AddCmdExport(L, "vehicles", "doesExist", l_vehicles_doesexist);
  AddCmdExport(L, "radar", "addShortRangeForContactPoint",
               l_radar_addshortrangeblipforcontactpoint);
  AddCmdExport(L, "peds", "freezePositionAndDontLoadCollision",
               l_peds_freezepositionanddontloadcollision);
  AddCmdExport(L, "objects", "freezePositionAndDontLoadCollision",
               l_objects_freezepositionanddontloadcollision);
  AddCmdExport(L, "fx", "setFadeAndJumpcutAfterRcExplosion",
               l_fx_setfadeandjumpcutafterrcexplosion);
}
