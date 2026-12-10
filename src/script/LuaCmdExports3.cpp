#include "common.h"
#include "LuaCmdExports.h"
#include "LuaHooks.h"

#include <ctype.h>

#include "Script.h"
#include "ScriptThreads.h"

// The byte code kept this on the script object; it is a pure function of the
// angle, so the ports carry their own.
static float
LimitAngleOnCircle(float angle)
{
	return angle < 0.0f ? angle + 360.0f : angle;
}

#include "AnimBlendAssociation.h"
#include "Bike.h"
#include "Boat.h"
#include "BulletInfo.h"
#include "CarAI.h"
#include "CarCtrl.h"
#include "CivilianPed.h"
#include "Cranes.h"
#include "DMAudio.h"
#include "Darkel.h"
#include "Explosion.h"
#include "Fire.h"
#include "Frontend.h"
#include "Garages.h"
#include "General.h"
#include "Heli.h"
#include "Hud.h"
#include "LuaModels.h"
#include "Messages.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Object.h"
#include "OnscreenTimer.h"
#include "ParticleObject.h"
#include "PathFind.h"
#include "Ped.h"
#include "PedRoutes.h"
#include "Phones.h"
#include "Physical.h"
#include "Pickups.h"
#include "Plane.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Population.h"
#include "Radar.h"
#include "Record.h"
#include "RpAnimBlend.h"
#include "Rubbish.h"
#include "SpecialFX.h"
#include "Stats.h"
#include "Streaming.h"
#include "Timer.h"
#include "TxdStore.h"
#include "User.h"
#include "Vehicle.h"
#include "Wanted.h"
#include "World.h"
#include "Zones.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Opcodes 800..999: the command bodies of that block, as methods on their modules.
// Each one is added with AddCmdExport; the opcode switch they were cases of is
// gone.
//
// The argument order is the one the opcode table lists, and a text key is an
// ordinary string argument (the body read it from the command's own key slot).
// Results come back in the opcode's order, a condition last.
//
// An entity handle that no longer names anything is a Lua error, the way the
// body's script_assert was: that is the one case where an opcode that used to
// crash now says so. The bodies that treated a missing pointer as an answer
// keep doing that.
//
// The cases Script4.cpp had commented out are here too, ported from that same
// comment: the drug run and the drop off, the chase scene recording, the
// Catalina heli, the kill frenzy, the military crane, the phone messages, the
// angled road switches, the crane and garage-type commands, the car visibility
// and wheel flags. A text key those bodies read from the command is an
// argument, the way the rest of the file takes one.
//
// Three things are still not here, and each is a different reason. The names
// whose state Lua owns now - the text lines and their styles, the rectangles
// and sprites, the trigger spheres, the stuck car checks - are bodies in
// core/cmd.lua, core/text.lua, core/rects.lua, core/spheres.lua and
// core/vehiclechecks.lua: the C++ they wrote to (CTheScripts::IntroTextLines,
// the sprite and rect lists, the sphere list, the script's own check timers)
// does not exist any more, so a method here would be a second copy of state
// nobody reads. CREATE_FLOATING_PACKAGE names the model MI_FLOATPACKAGE1, which
// this tree never defined (the body never compiled), and SWITCH_CAR_RADIO and
// SET_AUDIO_STREAM have no body in any version of this switch.
//
// The two cases behind GTA_SCRIPT_COLLECTIVE stay in Script4.cpp because the
// define is off in this build.

// The character a handle names, or a Lua error: every body below asserted the
// pointer, and the assert is the error. A negative handle is not an index and
// the pool would read behind its own flags for one, so it fails the same way an
// empty slot does.
static CPed *
PedAt(lua_State *L, int index)
{
	int32 handle = (int32)luaL_checkinteger(L, index);
	CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
	if(ped == nil)
		luaL_error(L, "peds: ped handle %d is gone", handle);
	return ped;
}

static CVehicle *
VehicleAt(lua_State *L, int index)
{
	int32 handle = (int32)luaL_checkinteger(L, index);
	CVehicle *vehicle = handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
	if(vehicle == nil)
		luaL_error(L, "vehicles: vehicle handle %d is gone", handle);
	return vehicle;
}

static CObject *
ObjectAt(lua_State *L, int index)
{
	int32 handle = (int32)luaL_checkinteger(L, index);
	CObject *object = handle >= 0 ? CPools::GetObjectPool()->GetAt(handle) : nil;
	if(object == nil)
		luaL_error(L, "objects: object handle %d is gone", handle);
	return object;
}

// The player a slot names, or a Lua error. The byte code read the slot
// unchecked; a Lua caller that passes a number that is not a player is told so
// instead of reading past the table.
static int32
PlayerSlot(lua_State *L, int index)
{
	int32 slot = (int32)luaL_checkinteger(L, index);
	if(slot < 0 || slot >= NUMPLAYERS)
		luaL_error(L, "player: %d is not a player slot", slot);
	return slot;
}

static CPlayerPed *
PlayerPedAt(lua_State *L, int index)
{
	int32 slot = PlayerSlot(L, index);
	CPlayerPed *ped = CWorld::Players[slot].m_pPed;
	if(ped == nil)
		luaL_error(L, "player: player %d has no ped", slot);
	return ped;
}

// An opcode flag is an integer, and any value but zero is on. A Lua caller may
// hand over a boolean instead, which is how the object API writes a flag, so
// both are accepted here; lua_toboolean alone would read the number 0 as true.
static bool
Flag(lua_State *L, int index)
{
	if(lua_isboolean(L, index))
		return lua_toboolean(L, index) != 0;
	return luaL_checkinteger(L, index) != 0;
}

// A text key cut to the eight characters the old script space held, the same
// copy ReadTextLabelFromScript made: a longer key is not silently longer here,
// and the bytes a short one does not use stay zero.
static void
TextKey(lua_State *L, int index, char *buf)
{
	strncpy(buf, luaL_checkstring(L, index), KEY_LENGTH_IN_SCRIPT);
	buf[KEY_LENGTH_IN_SCRIPT - 1] = '\0';
}

// ---------------------------------------------------------------------- peds

// IS_CHAR_IN_PLAYERS_GROUP: the character's leader is that player's ped, and
// the character is not waiting to be called closer.
static int
l_peds_isinplayersgroup(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CPed *leader = PlayerPedAt(L, 2);
	lua_pushboolean(L, ped->m_leader == leader && !ped->bWaitForLeaderToComeCloser);
	return 1;
}

// EXPLODE_CHAR_HEAD: a sniper round to the head.
static int
l_peds_explodehead(lua_State *L)
{
	PedAt(L, 1)->InflictDamage(nil, WEAPONTYPE_SNIPERRIFLE, 1000.0f, PEDPIECE_HEAD, 0);
	return 0;
}

static int
l_player_explodehead(lua_State *L)
{
	PlayerPedAt(L, 1)->InflictDamage(nil, WEAPONTYPE_SNIPERRIFLE, 1000.0f, PEDPIECE_HEAD, 0);
	return 0;
}

// START_CHAR_FIRE: a script fire on the character, and its handle.
static int
l_peds_startfire(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	lua_pushinteger(L, gFireManager.StartScriptFire(ped->GetPosition(), ped, 0.8f, 1));
	return 1;
}

// REMOVE_CHAR_ELEGANTLY: a mission character goes back to the population and
// fades out, or is removed outright when it is sitting in a car. A handle that
// is already gone does nothing, which is what the body did, and the cleanup
// entry goes either way.
static int
l_peds_removeelegantly(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
	if(ped != nil && ped->CharCreatedBy == MISSION_CHAR){
		CWorld::RemoveReferencesToDeletedObject(ped);
		if(ped->bInVehicle && ped->m_pMyVehicle)
			CTheScripts::RemoveThisPed(ped);
		else{
			ped->CharCreatedBy = RANDOM_CHAR;
			ped->bRespondsToThreats = true;
			ped->bScriptObjectiveCompleted = false;
			ped->ClearLeader();
			--CPopulation::ms_nTotalMissionPeds;
			ped->bFadeOut = true;
			CWorld::RemoveReferencesToDeletedObject(ped);
		}
	}
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_CHAR);
	return 0;
}

static int
l_peds_setstayinsameplace(lua_State *L)
{
	PedAt(L, 1)->bKindaStayInSamePlace = Flag(L, 2) != 0;
	return 0;
}

static int
l_peds_setbleeding(lua_State *L)
{
	PedAt(L, 1)->bPedIsBleeding = Flag(L, 2) != 0;
	return 0;
}

static int
l_peds_setvisible(lua_State *L)
{
	PedAt(L, 1)->bIsVisible = Flag(L, 2) != 0;
	return 0;
}

static int
l_peds_setcantbedraggedout(lua_State *L)
{
	PedAt(L, 1)->bDontDragMeOutCar = Flag(L, 2) != 0;
	return 0;
}

// UNDRESS_CHAR: the model set is looked up by a lower case name.
static int
l_peds_undress(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	char name[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 2, name);
	for(int i = 0; i < KEY_LENGTH_IN_SCRIPT; i++)
		name[i] = tolower(name[i]);
	ped->Undress(name);
	return 0;
}

static int
l_peds_dress(lua_State *L)
{
	PedAt(L, 1)->Dress();
	return 0;
}

// SET_CHAR_OBJ_HAIL_TAXI / STEAL_ANY_CAR / LEAVE_ANY_CAR: the three objectives
// the block sets on a character.
static int
l_peds_setobjhailtaxi(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_HAIL_TAXI);
	return 0;
}

static int
l_peds_setobjstealanycar(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_STEAL_ANY_CAR);
	return 0;
}

static int
l_peds_setobjleaveanycar(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_LEAVE_CAR, ped->m_pMyVehicle);
	return 0;
}

// SET_CHAR_WAIT_STATE: the timer argument is a neighbour of the state, and a
// negative one means the state has none.
static int
l_peds_setwaitstate(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	int32 state = (int32)luaL_checkinteger(L, 2);
	int32 timer = (int32)luaL_optinteger(L, 3, -1);
	ped->SetWaitState((eWaitState)state, timer >= 0 ? &timer : nil);
	return 0;
}

// IS_CHAR_MALE: everything but the two female ped types answers yes, which is
// what the opcode asked.
static int
l_peds_ismale(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	lua_pushboolean(L, ped->m_nPedType != PEDTYPE_CIVFEMALE && ped->m_nPedType != PEDTYPE_PROSTITUTE);
	return 1;
}

// ADD_ARMOUR_TO_CHAR: what the character has plus the amount, held between 0
// and 100. The three-branch clamp passes a value that is neither too low nor
// too high through unchanged, which is the engine's Clamp.
static int
l_peds_addarmour(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	int32 amount = (int32)luaL_checkinteger(L, 2);
	ped->m_fArmour = Clamp(ped->m_fArmour + amount, 0.0f, 100.0f);
	return 0;
}

// WARP_CHAR_FROM_CAR_TO_COORD: the whole exit-from-car sequence, then the
// teleport and the space cleared around it.
static int
l_peds_warpfromcartocoord(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CVector pos;
	pos.x = (float)luaL_checknumber(L, 2);
	pos.y = (float)luaL_checknumber(L, 3);
	pos.z = (float)luaL_checknumber(L, 4);
	if(pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);

	if(ped->bInVehicle){
		if(ped->m_pMyVehicle->bIsBus)
			ped->bRenderPedInCar = true;
		if(ped->m_pMyVehicle->pDriver == ped){
			ped->m_pMyVehicle->RemoveDriver();
			ped->m_pMyVehicle->SetStatus(STATUS_ABANDONED);
			ped->m_pMyVehicle->bEngineOn = false;
			ped->m_pMyVehicle->AutoPilot.m_nCruiseSpeed = 0;
			ped->m_pMyVehicle->SetMoveSpeed(0.0f, 0.0f, -0.00001f);
			ped->m_pMyVehicle->SetTurnSpeed(0.0f, 0.0f, 0.0f);
		}else{
			ped->m_pMyVehicle->RemovePassenger(ped);
		}
		if(ped->m_vehDoor){
			if(ped->GetPedState() == PED_EXIT_CAR || ped->GetPedState() == PED_DRAG_FROM_CAR){
				uint8 flags = 0;
				if(ped->m_pMyVehicle->IsBike()){
					if(ped->m_vehDoor == CAR_DOOR_LF ||
					   ped->m_vehDoor == CAR_DOOR_RF ||
					   ped->m_vehDoor == CAR_WINDSCREEN)
						flags = CAR_DOOR_FLAG_LF | CAR_DOOR_FLAG_RF;
					else if(ped->m_vehDoor == CAR_DOOR_LR ||
					        ped->m_vehDoor == CAR_DOOR_RR)
						flags = CAR_DOOR_FLAG_LR | CAR_DOOR_FLAG_RR;
				}
				else {
					switch (ped->m_vehDoor) {
					case CAR_DOOR_LF:
						flags = ped->m_pMyVehicle->m_nNumMaxPassengers != 0 ? CAR_DOOR_FLAG_LF : CAR_DOOR_FLAG_LF | CAR_DOOR_FLAG_LR;
						break;
					case CAR_DOOR_LR:
						flags = ped->m_pMyVehicle->m_nNumMaxPassengers != 0 ? CAR_DOOR_FLAG_LR : CAR_DOOR_FLAG_LF | CAR_DOOR_FLAG_LR;
						break;
					case CAR_DOOR_RF:
						flags = CAR_DOOR_FLAG_RF;
						break;
					case CAR_DOOR_RR:
						flags = CAR_DOOR_FLAG_RR;
						break;
					}
				}
				ped->m_pMyVehicle->m_nGettingOutFlags &= ~flags;
				ped->m_pMyVehicle->ProcessOpenDoor(ped->m_vehDoor, ANIM_STD_NUM, 0.0f);
			}
		}
	}

	ped->RemoveInCarAnims();
	ped->bInVehicle = false;
	ped->m_pMyVehicle = nil;
	ped->SetPedState(PED_IDLE);
	ped->m_nLastPedState = PED_NONE;
	ped->bUsesCollision = true;
	ped->SetMoveSpeed(0.0f, 0.0f, 0.0f);
	ped->ReplaceWeaponWhenExitingVehicle();
	if(ped->m_pVehicleAnim)
		ped->m_pVehicleAnim->blendDelta = -1000.0f;
	ped->m_pVehicleAnim = nil;
	ped->RestartNonPartialAnims();
	ped->SetMoveState(PEDMOVE_NONE);
	CAnimManager::BlendAnimation(ped->GetClump(), ped->m_animGroup, ANIM_STD_IDLE, 1000.0f);
	pos.z += ped->GetDistanceFromCentreOfMassToBaseOfModel();
	ped->Teleport(pos);
	CTheScripts::ClearSpaceForMissionEntity(pos, ped);
	return 0;
}

// WARP_CHAR_INTO_CAR: the objective, then the warp that puts him in the seat.
static int
l_peds_warpintocar(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CVehicle *vehicle = VehicleAt(L, 2);
	ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, vehicle);
	ped->WarpPedIntoCar(vehicle);
	return 0;
}

// STORE_CAR_CHAR_IS_IN_NO_SAVE: the car the character is in, if any. Not being
// in one is the pool's answer for a null pointer, which is an out-of-range
// read; the body passed that through, and the handle it produced was what a
// script compared against.
static int
l_peds_storecarisin(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CVehicle *vehicle = ped->bInVehicle ? ped->m_pMyVehicle : nil;
	lua_pushinteger(L, CPools::GetVehiclePool()->GetIndex(vehicle));
	return 1;
}

// CREATE_RANDOM_CHAR: a civilian of the zone's group at the coordinate, the
// model chosen by the population and loaded if it was not.
static int
l_peds_createrandom(lua_State *L)
{
	CZoneInfo zoneinfo;
	CTheZones::GetZoneInfoForTimeOfDay(&CWorld::Players[CWorld::PlayerInFocus].GetPos(), &zoneinfo);
	int mi = 0;
	ePedType pedtype = PEDTYPE_COP;
	int attempt = 0;
	while (pedtype != PEDTYPE_CIVMALE && pedtype != PEDTYPE_CIVFEMALE && attempt < 5) {
		mi = CPopulation::ChooseCivilianOccupation(zoneinfo.pedGroup);
		if (CModelInfo::GetModelInfo(mi)->GetRwObject())
			pedtype = ((CPedModelInfo*)(CModelInfo::GetModelInfo(mi)))->m_pedType;
		attempt++;
	}
	if (!CModelInfo::GetModelInfo(mi)->GetRwObject()) {
		mi = MI_MALE01;
		pedtype = ((CPedModelInfo*)(CModelInfo::GetModelInfo(mi)))->m_pedType;
	}
	CPed *ped = new CCivilianPed(pedtype, mi);
	ped->CharCreatedBy = MISSION_CHAR;
	ped->bRespondsToThreats = false;
	ped->bAllowMedicsToReviveMe = false;
	ped->bIsPlayerFriend = false;

	CVector pos;
	pos.x = (float)luaL_checknumber(L, 1);
	pos.y = (float)luaL_checknumber(L, 2);
	pos.z = (float)luaL_checknumber(L, 3);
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

static int
l_peds_setdensitymultiplier(lua_State *L)
{
	CPopulation::PedDensityMultiplier = (float)luaL_checknumber(L, 1);
	return 0;
}

static int
l_peds_forcerandomtype(lua_State *L)
{
	CPopulation::m_AllRandomPedsThisType = (int32)luaL_checkinteger(L, 1);
	return 0;
}

// SET_CHAR_OBJ_CATCH_TRAIN: the objective the train chase gives a character.
static int
l_peds_setobjcatchtrain(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_CATCH_TRAIN);
	return 0;
}

// HAS_CHAR_SPOTTED_CHAR: whether the first character's line of sight reaches the
// second one, which is the engine's own test.
static int
l_peds_hasspotted(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CPed *target = PedAt(L, 2);
	lua_pushboolean(L, ped->OurPedCanSeeThisOne(target));
	return 1;
}

// SET_CHAR_ANIM_SPEED: the playback speed of the animation the character is
// playing, which is the first association on its clump.
static int
l_peds_setanimspeed(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	float speed = (float)luaL_checknumber(L, 2);
	CAnimBlendAssociation *assoc = RpAnimBlendClumpGetFirstAssociation(ped->GetClump());
	if (assoc)
		assoc->speed = speed;
	return 0;
}

// SWITCH_PED_ROADS_*_ANGLED and SWITCH_ROADS_*_ANGLED: the path nodes in the
// rectangle between the two corners, out to the width, switched on or off. The
// last two arguments are the path finder's own: 0 turns the ped nodes over and
// 1 the car nodes, and the mode is on or off.
static void
SwitchAngledRoads(lua_State *L, uint8 type, uint8 on)
{
	ThePaths.SwitchRoadsInAngledArea(
		(float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
		(float)luaL_checknumber(L, 4), (float)luaL_checknumber(L, 5), (float)luaL_checknumber(L, 6),
		(float)luaL_checknumber(L, 7), type, on);
}

static int
l_peds_switchroadsonangled(lua_State *L)
{
	SwitchAngledRoads(L, 0, 1);
	return 0;
}

static int
l_peds_switchroadsoffangled(lua_State *L)
{
	SwitchAngledRoads(L, 0, 0);
	return 0;
}

// -------------------------------------------------------------------- player

static int
l_player_setnevergetstired(lua_State *L)
{
	int32 slot = PlayerSlot(L, 1);
	CWorld::Players[slot].m_bInfiniteSprint = Flag(L, 2) != 0;
	return 0;
}

static int
l_player_setfastreload(lua_State *L)
{
	int32 slot = PlayerSlot(L, 1);
	CWorld::Players[slot].m_bFastReload = Flag(L, 2) != 0;
	return 0;
}

static int
l_player_setvisible(lua_State *L)
{
	PlayerPedAt(L, 1)->bIsVisible = Flag(L, 2) != 0;
	return 0;
}

// ADD_ARMOUR_TO_PLAYER: the same clamp as the character's, but the ceiling is
// the player's own maximum.
static int
l_player_addarmour(lua_State *L)
{
	int32 slot = PlayerSlot(L, 1);
	int32 amount = (int32)luaL_checkinteger(L, 2);
	CPlayerPed *ped = CWorld::Players[slot].m_pPed;
	if(ped == nil)
		luaL_error(L, "player: player %d has no ped", slot);
	ped->m_fArmour = Clamp(ped->m_fArmour + amount, 0.0f, CWorld::Players[slot].m_nMaxArmour);
	return 0;
}

static int
l_player_warpintocar(lua_State *L)
{
	CPed *ped = PlayerPedAt(L, 1);
	CVehicle *vehicle = VehicleAt(L, 2);
	ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, vehicle);
	ped->WarpPedIntoCar(vehicle);
	return 0;
}

static int
l_player_removeallweapons(lua_State *L)
{
	PlayerPedAt(L, 1)->ClearWeapons();
	return 0;
}

// SET_EVERYONE_IGNORE_PLAYER: ignored, and the law enforcers are stopped where
// they are the moment it is turned on.
static int
l_player_seteveryoneignore(lua_State *L)
{
	CPlayerPed *ped = PlayerPedAt(L, 1);
	if(Flag(L, 2)){
		ped->m_pWanted->m_bIgnoredByEveryone = true;
		CWorld::StopAllLawEnforcersInTheirTracks();
	}
	else {
		ped->m_pWanted->m_bIgnoredByEveryone = false;
	}
	return 0;
}

static int
l_player_storecarisin(lua_State *L)
{
	CPed *ped = PlayerPedAt(L, 1);
	CVehicle *vehicle = ped->bInVehicle ? ped->m_pMyVehicle : nil;
	lua_pushinteger(L, CPools::GetVehiclePool()->GetIndex(vehicle));
	return 1;
}

// SET_CAMERA_BEHIND_PLAYER and SET_CAMERA_IN_FRONT_OF_PLAYER: the two script
// camera placements, each one call.
static int
l_player_setcamerabehind(lua_State *L)
{
	(void)L;
	TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
	return 0;
}

static int
l_player_setcamerainfront(lua_State *L)
{
	(void)L;
	TheCamera.SetCameraDirectlyInFrontForFollowPed_CamOnAString();
	return 0;
}

// SAVE_PLAYER_FROM_FIRES: the fire around the player is put out, out to three
// metres.
static int
l_player_savefromfires(lua_State *L)
{
	int32 slot = PlayerSlot(L, 1);
	gFireManager.ExtinguishPoint(CWorld::Players[slot].GetPos(), 3.0f);
	return 0;
}

// GIVE_PLAYER_DETONATOR: the detonator the garage bombs are set off with.
static int
l_player_givedetonator(lua_State *L)
{
	(void)L;
	CGarages::GivePlayerDetonator();
	return 0;
}

// ------------------------------------------------------------------ vehicles

// ANCHOR_BOAT: only a boat has the flag, and the body said so with an assert.
static int
l_vehicles_anchor(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	CVehicle *vehicle = VehicleAt(L, 1);
	if(vehicle->m_vehType != VEHICLE_TYPE_BOAT)
		return luaL_error(L, "vehicles.anchor: vehicle %d is not a boat", handle);
	((CBoat*)vehicle)->m_bIsAnchored = Flag(L, 2) != 0;
	return 0;
}

// START_CAR_FIRE: a script fire on the car, and its handle.
static int
l_vehicles_startfire(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	lua_pushinteger(L, gFireManager.StartScriptFire(vehicle->GetPosition(), vehicle, 0.8f, 1));
	return 1;
}

// GET_RANDOM_CAR_OF_TYPE_IN_AREA: one random car or bike of a model (or any
// model with a negative one) inside the area, made a mission car, and its
// handle; -1 when the sweep found none. The whole pool is visited, so the last
// match is the one that answers.
static int
l_vehicles_getrandomoftypeinarea(lua_State *L)
{
	float infX = (float)luaL_checknumber(L, 1);
	float infY = (float)luaL_checknumber(L, 2);
	float supX = (float)luaL_checknumber(L, 3);
	float supY = (float)luaL_checknumber(L, 4);
	int32 model = (int32)luaL_checkinteger(L, 5);

	int32 handle = -1;
	uint32 i = CPools::GetVehiclePool()->GetSize();
	while (i--) {
		CVehicle* pVehicle = CPools::GetVehiclePool()->GetSlot(i);
		if (!pVehicle)
			continue;
		if (pVehicle->GetVehicleAppearance() != VEHICLE_APPEARANCE_CAR && pVehicle->GetVehicleAppearance() != VEHICLE_APPEARANCE_BIKE)
			continue;
		if (!pVehicle->bUsesCollision)
			continue;
		if (model != pVehicle->GetModelIndex() && model >= 0)
			continue;
		if (pVehicle->VehicleCreatedBy != RANDOM_VEHICLE)
			continue;
		if (!pVehicle->IsWithinArea(infX, infY, supX, supY))
			continue;
		handle = CPools::GetVehiclePool()->GetIndex(pVehicle);
		pVehicle->VehicleCreatedBy = MISSION_VEHICLE;
		++CCarCtrl::NumMissionCars;
		--CCarCtrl::NumRandomCars;
		if (CScriptThreads::CurrentIsMission())
			CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CAR);
	}
	lua_pushinteger(L, handle);
	return 1;
}

static int
l_vehicles_setram(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	CVehicle *target = VehicleAt(L, 2);
	CCarAI::TellCarToRamOtherCar(vehicle, target);
	return 0;
}

static int
l_vehicles_switchsiren(lua_State *L)
{
	VehicleAt(L, 1)->m_bSirenOrAlarm = Flag(L, 2) != 0;
	return 0;
}

// SET_CAR_WATERTIGHT: the flag lives on the two derived classes, so a vehicle
// that is neither is left alone, as the body did.
static int
l_vehicles_setwatertight(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	if (vehicle->IsBike()) {
		CBike* pBike = (CBike*)vehicle;
		pBike->bWaterTight = Flag(L, 2) != 0;
	}
	else if (vehicle->IsCar()) {
		CAutomobile* pCar = (CAutomobile*)vehicle;
		pCar->bWaterTight = Flag(L, 2) != 0;
	}
	return 0;
}

// TURN_CAR_TO_FACE_COORD: the heading from the car to the coordinate, which
// points from the coordinate back at the car, so half a turn is added.
static int
l_vehicles_turntofacecoord(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	float x = (float)luaL_checknumber(L, 2);
	float y = (float)luaL_checknumber(L, 3);
	const CVector& pos = vehicle->GetPosition();
	float heading = CGeneral::GetATanOfXY(pos.x - x, pos.y - y) + HALFPI;
	if (heading > TWOPI)
		heading -= TWOPI;
	vehicle->SetHeading(heading);
	return 0;
}

static int
l_vehicles_setstatus(lua_State *L)
{
	VehicleAt(L, 1)->SetStatus((uint8)luaL_checkinteger(L, 2));
	return 0;
}

static int
l_vehicles_setstrong(lua_State *L)
{
	VehicleAt(L, 1)->bTakeLessDamage = Flag(L, 2) != 0;
	return 0;
}

// CREATE_RANDOM_CAR_FOR_CAR_PARK: one of the models a car park may show, picked
// from the loaded ones, put at the coordinate facing the heading. Thirty random
// cars is the cap the body had.
static int
l_vehicles_createrandomforpark(lua_State *L)
{
	if (CCarCtrl::NumRandomCars >= 30)
		return 0;
	int attempts;
	int model = -1;
	int index = CGeneral::GetRandomNumberInRange(0, MAXVEHICLESLOADED);
	for (attempts = 0; attempts < MAXVEHICLESLOADED; attempts++) {
		if (model != -1)
			break;
		model = CStreaming::ms_vehiclesLoaded[index];
		if (model == -1)
			continue;
		if (CModelInfo::IsCarModel(model) || CModelInfo::IsBikeModel(model)) {
			int32 _mi = model;
			if (_mi == MI_LANDSTAL || _mi == MI_LINERUN || _mi == MI_RIO || _mi == MI_FIRETRUCK || _mi == MI_TRASH || _mi == MI_STRETCH ||
				_mi == MI_VOODOO || _mi == MI_MULE || _mi == MI_AMBULAN || _mi == MI_FBICAR || _mi == MI_MRWHOOP || _mi == MI_BFINJECT ||
				_mi == MI_HUNTER || _mi == MI_POLICE || _mi == MI_ENFORCER || _mi == MI_SECURICA || _mi == MI_PREDATOR || _mi == MI_BUS ||
				_mi == MI_RHINO || _mi == MI_BARRACKS || _mi == MI_CUBAN || _mi == MI_CHOPPER || _mi == MI_ANGEL || _mi == MI_COACH ||
				_mi == MI_RCBANDIT || _mi == MI_ROMERO || _mi == MI_PACKER || _mi == MI_SENTXS || _mi == MI_SQUALO || _mi == MI_SEASPAR ||
				_mi == MI_PIZZABOY || _mi == MI_GANGBUR || _mi == MI_AIRTRAIN || _mi == MI_DEADDODO || _mi == MI_SPEEDER || _mi == MI_REEFER ||
				_mi == MI_TROPIC || _mi == MI_FLATBED || _mi == MI_YANKEE || _mi == MI_CADDY || _mi == MI_ZEBRA || _mi == MI_TOPFUN ||
				_mi == MI_SKIMMER || _mi == MI_RCBARON || _mi == MI_RCRAIDER || _mi == MI_SPARROW || _mi == MI_PATRIOT || _mi == MI_LOVEFIST ||
				_mi == MI_COASTG || _mi == MI_DINGHY || _mi == MI_HERMES || _mi == MI_SABRETUR || _mi == MI_PHEONIX || _mi == MI_WALTON ||
				_mi == MI_COMET || _mi == MI_DELUXO || _mi == MI_BURRITO || _mi == MI_SPAND || _mi == MI_MARQUIS || _mi == MI_BAGGAGE ||
				_mi == MI_KAUFMAN || _mi == MI_MAVERICK || _mi == MI_VCNMAV || _mi == MI_RANCHER || _mi == MI_FBIRANCH || _mi == MI_JETMAX ||
				_mi == MI_HOTRING || _mi == MI_SANDKING || _mi == MI_BLISTAC || _mi == MI_POLMAV || _mi == MI_BOXVILLE || _mi == MI_BENSON ||
				_mi == MI_MESA || _mi == MI_RCGOBLIN || _mi == MI_HOTRINA || _mi == MI_HOTRINB || _mi == MI_BLOODRA || _mi == MI_BLOODRB ||
				_mi == MI_VICECHEE)
			{
				model = -1;
			}
			else if (_mi == MI_IDAHO || _mi == MI_STINGER || _mi == MI_PEREN || _mi == MI_SENTINEL || _mi == MI_MANANA || _mi == MI_INFERNUS ||
				_mi == MI_PONY || _mi == MI_CHEETAH || _mi == MI_MOONBEAM || _mi == MI_ESPERANT || _mi == MI_TAXI || _mi == MI_WASHING ||
				_mi == MI_BOBCAT || _mi == MI_BANSHEE || _mi == MI_CABBIE || _mi == MI_STALLION || _mi == MI_RUMPO || _mi == MI_ADMIRAL ||
				_mi == MI_PCJ600 || _mi == MI_FAGGIO || _mi == MI_FREEWAY || _mi == MI_GLENDALE || _mi == MI_OCEANIC || _mi == MI_SANCHEZ ||
				_mi == MI_SABRE || _mi == MI_REGINA || _mi == MI_VIRGO || _mi == MI_GREENWOO)
			{
				// Valid car park model, nothing to do.
			}
			else
			{
				printf("CREATE_RANDOM_CAR_FOR_CAR_PARK - Unknown car model %d\n", CStreaming::ms_vehiclesLoaded[index]);
				model = -1;
			}
		}
		else
			model = -1;
		if (++index >= 50)
			index = 0;
	}
	if (model == -1)
		return 0;
	CVehicle* car;
	if (CModelInfo::IsBikeModel(model)) {
		car = new CBike(model, RANDOM_VEHICLE);
		((CBike*)(car))->bIsStanding = true;
	}
	else
		car = new CAutomobile(model, RANDOM_VEHICLE);
	CVector pos;
	pos.x = (float)luaL_checknumber(L, 1);
	pos.y = (float)luaL_checknumber(L, 2);
	pos.z = (float)luaL_checknumber(L, 3);
	pos.z += car->GetDistanceFromCentreOfMassToBaseOfModel();
	car->SetPosition(pos);
	car->SetHeading(DEGTORAD((float)luaL_checknumber(L, 4)));
	CTheScripts::ClearSpaceForMissionEntity(pos, car);
	car->SetStatus(STATUS_ABANDONED);
	car->bIsLocked = false;
	car->bIsCarParkVehicle = true;
	CCarCtrl::JoinCarWithRoadSystem(car);
	car->AutoPilot.m_nCarMission = MISSION_NONE;
	car->AutoPilot.m_nTempAction = TEMPACT_NONE;
	car->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_STOP_FOR_CARS;
	car->AutoPilot.m_nCruiseSpeed = car->AutoPilot.m_fMaxTrafficSpeed = 9.0f;
	car->AutoPilot.m_nCurrentLane = car->AutoPilot.m_nNextLane = 0;
	car->bEngineOn = false;
	car->m_nZoneLevel = CTheZones::GetLevelFromPosition(&pos);
	CWorld::Add(car);
	return 0;
}

// GET_CLOSEST_CAR_NODE_WITH_HEADING: a node near the coordinate, the position
// it stands for, and the heading a car is placed with there.
static int
l_vehicles_getclosestnodewithheading(lua_State *L)
{
	CVector pos;
	pos.x = (float)luaL_checknumber(L, 1);
	pos.y = (float)luaL_checknumber(L, 2);
	pos.z = (float)luaL_checknumber(L, 3);
	if (pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	int node = ThePaths.FindNodeClosestToCoors(pos, 0, 999999.9f, true, true);
	CVector coors = ThePaths.FindNodeCoorsForScript(node);
	float heading = ThePaths.FindNodeOrientationForCarPlacement(node);
	lua_pushnumber(L, coors.x);
	lua_pushnumber(L, coors.y);
	lua_pushnumber(L, coors.z);
	lua_pushnumber(L, heading);
	return 4;
}

// GET_RANDOM_CAR_OF_TYPE_IN_ZONE: a random car or bike of a model (any model
// with a negative one) inside a named navigation zone, made a mission car, and
// its handle; -1 when the sweep found none. A label the zone table does not
// know is no zone, and the sweep has nothing to answer for it.
static int
l_vehicles_getrandomoftypeinzone(lua_State *L)
{
	char zone[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, zone);
	int32 model = (int32)luaL_checkinteger(L, 2);
	int zone_id = CTheZones::FindZoneByLabelAndReturnIndex(zone, ZONE_DEFAULT);
	if (zone_id < 0) {
		printf("Couldn't find zone - %s\n", zone);
		lua_pushinteger(L, -1);
		return 1;
	}
	CZone *pZone = CTheZones::GetNavigationZone(zone_id);
	int32 handle = -1;
	uint32 i = CPools::GetVehiclePool()->GetSize();
	while (i--) {
		CVehicle *pVehicle = CPools::GetVehiclePool()->GetSlot(i);
		if (!pVehicle)
			continue;
		if (model != pVehicle->GetModelIndex() && model >= 0)
			continue;
		if (pVehicle->VehicleCreatedBy != RANDOM_VEHICLE)
			continue;
		if (!CTheZones::PointLiesWithinZone(&pVehicle->GetPosition(), pZone))
			continue;
		handle = CPools::GetVehiclePool()->GetIndex(pVehicle);
		pVehicle->VehicleCreatedBy = MISSION_VEHICLE;
		++CCarCtrl::NumMissionCars;
		--CCarCtrl::NumRandomCars;
		if (CScriptThreads::CurrentIsMission())
			CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CAR);
	}
	lua_pushinteger(L, handle);
	return 1;
}

// SET_CAR_BLOCK_CAR: the car AI that keeps a car across the way of another one.
static int
l_vehicles_setblock(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	CVehicle *target = VehicleAt(L, 2);
	CCarAI::TellCarToBlockOtherCar(vehicle, target);
	return 0;
}

// SET_CAR_FUNNY_SUSPENSION: the body said "no action" after the handle check, so
// what is left of it is that check, and the module already does it.
static int
l_vehicles_setfunnysuspension(lua_State *L)
{
	VehicleAt(L, 1);
	return 0;
}

// SET_CAR_BIG_WHEELS: the flag on an automobile, which is the only kind that has
// it; the body said so with an assert.
static int
l_vehicles_setbigwheels(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	CVehicle *vehicle = VehicleAt(L, 1);
	if (vehicle->m_vehType != VEHICLE_TYPE_CAR)
		return luaL_error(L, "vehicles.setBigWheels: vehicle %d is not a car", handle);
	((CAutomobile*)vehicle)->bBigWheels = Flag(L, 2) != 0;
	return 0;
}

static int
l_vehicles_setvisible(lua_State *L)
{
	VehicleAt(L, 1)->bIsVisible = Flag(L, 2) != 0;
	return 0;
}

// HAS_DRUG_PLANE_BEEN_SHOT_DOWN: the incoming plane of the drug run.
static int
l_vehicles_hasdrugbeenshotdown(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, CPlane::HasCesnaBeenDestroyed());
	return 1;
}

// HAS_DROP_OFF_PLANE_BEEN_SHOT_DOWN: the plane the drop off waits for.
static int
l_vehicles_hasdropoffbeenshotdown(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, CPlane::HasDropOffCesnaBeenShotDown());
	return 1;
}

// FIND_DROP_OFF_PLANE_COORDINATES / FIND_DRUG_PLANE_COORDINATES: where the plane
// the script is waiting for is.
static int
l_vehicles_finddropoffcoordinates(lua_State *L)
{
	(void)L;
	CVector pos = CPlane::FindDropOffCesnaCoordinates();
	lua_pushnumber(L, pos.x);
	lua_pushnumber(L, pos.y);
	lua_pushnumber(L, pos.z);
	return 3;
}

static int
l_vehicles_finddrugcoordinates(lua_State *L)
{
	(void)L;
	CVector pos = CPlane::FindDrugPlaneCoordinates();
	lua_pushnumber(L, pos.x);
	lua_pushnumber(L, pos.y);
	lua_pushnumber(L, pos.z);
	return 3;
}

// IS_CRANE_LIFTING_CAR: whether the crane near the point has this car on the
// hook. A handle that names nothing is on no hook, which is what the body's
// plain pool read answered.
static int
l_vehicles_iscranelifting(lua_State *L)
{
	float x = (float)luaL_checknumber(L, 1);
	float y = (float)luaL_checknumber(L, 2);
	int32 handle = (int32)luaL_checkinteger(L, 3);
	CVehicle *vehicle = handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
	lua_pushboolean(L, CCranes::IsThisCarPickedUp(x, y, vehicle));
	return 1;
}

// CHANGE_GARAGE_TYPE_WITH_CAR_MODEL: what kind of garage this one is, and the car
// model it is for.
static int
l_vehicles_changegaragetypewithmodel(lua_State *L)
{
	CGarages::ChangeGarageType((int16)luaL_checkinteger(L, 1), (uint8)luaL_checkinteger(L, 2),
		(int32)luaL_checkinteger(L, 3));
	return 0;
}

static int
l_vehicles_isvisiblydamaged(lua_State *L)
{
	lua_pushboolean(L, VehicleAt(L, 1)->bIsDamaged);
	return 1;
}

// The Catalina helicopter of the mission that opens the second island: the
// fly-by that brings it in, the take off, the removal, the question, the grab
// that answers its handle and the flight away.
static int
l_vehicles_startcatalina(lua_State *L)
{
	(void)L;
	CHeli::StartCatalinaFlyBy();
	return 0;
}

static int
l_vehicles_catalinatakeoff(lua_State *L)
{
	(void)L;
	CHeli::CatalinaTakeOff();
	return 0;
}

static int
l_vehicles_removecatalina(lua_State *L)
{
	(void)L;
	CHeli::RemoveCatalinaHeli();
	return 0;
}

static int
l_vehicles_hascatalinabeenshotdown(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, CHeli::HasCatalinaBeenShotDown());
	return 1;
}

static int
l_vehicles_grabcatalina(lua_State *L)
{
	(void)L;
	CHeli *heli = CHeli::FindPointerToCatalinasHeli();
	lua_pushinteger(L, heli ? CPools::GetVehiclePool()->GetIndex(heli) : -1);
	return 1;
}

static int
l_vehicles_catalinaway(lua_State *L)
{
	(void)L;
	CHeli::MakeCatalinaHeliFlyAway();
	return 0;
}

// --------------------------------------------------------------------- world

// SET_ZONE_GROUP: the ped group the zone and every zone sharing the label
// keeps for a part of the day.
static int
l_world_setzonegroup(lua_State *L)
{
	char zone[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, zone);
	int32 day = (int32)luaL_checkinteger(L, 2);
	int32 group = (int32)luaL_checkinteger(L, 3);
	int zone_id = CTheZones::FindZoneByLabelAndReturnIndex(zone, ZONE_INFO);
	if (zone_id < 0) {
		printf("Couldn't find zone - %s\n", zone);
		return 0;
	}
	while (zone_id >= 0) {
		CTheZones::SetPedGroup(zone_id, day, group);
		zone_id = CTheZones::FindNextZoneByLabelAndReturnIndex(zone, ZONE_INFO);
	}
	return 0;
}

// IS_AREA_OCCUPIED: anything of the kinds asked for inside the box. The two
// corners are sorted first, because the search wants a minimum and a maximum.
static int
l_world_isareaoccupied(lua_State *L)
{
	float infX = (float)luaL_checknumber(L, 1);
	float infY = (float)luaL_checknumber(L, 2);
	float infZ = (float)luaL_checknumber(L, 3);
	float supX = (float)luaL_checknumber(L, 4);
	float supY = (float)luaL_checknumber(L, 5);
	float supZ = (float)luaL_checknumber(L, 6);
	if (infX > supX) {
		infX = supX;
		supX = (float)luaL_checknumber(L, 1);
	}
	if (infY > supY) {
		infY = supY;
		supY = (float)luaL_checknumber(L, 2);
	}
	if (infZ > supZ) {
		infZ = supZ;
		supZ = (float)luaL_checknumber(L, 3);
	}
	int16 total;
	CWorld::FindObjectsIntersectingCube(CVector(infX, infY, infZ), CVector(supX, supY, supZ), &total, 2, nil,
		Flag(L, 7), Flag(L, 8), Flag(L, 9), Flag(L, 10), Flag(L, 11));
	lua_pushboolean(L, total > 0);
	return 1;
}

static int
l_world_issniperbulletinarea(lua_State *L)
{
	float infX = (float)luaL_checknumber(L, 1);
	float infY = (float)luaL_checknumber(L, 2);
	float infZ = (float)luaL_checknumber(L, 3);
	float supX = (float)luaL_checknumber(L, 4);
	float supY = (float)luaL_checknumber(L, 5);
	float supZ = (float)luaL_checknumber(L, 6);
	if (infX > supX) {
		infX = supX;
		supX = (float)luaL_checknumber(L, 1);
	}
	if (infY > supY) {
		infY = supY;
		supY = (float)luaL_checknumber(L, 2);
	}
	if (infZ > supZ) {
		infZ = supZ;
		supZ = (float)luaL_checknumber(L, 3);
	}
	lua_pushboolean(L, CBulletInfo::TestForSniperBullet(infX, supX, infY, supY, infZ, supZ));
	return 1;
}

static int
l_world_opengarage(lua_State *L)
{
	CGarages::OpenGarage((int16)luaL_checkinteger(L, 1));
	return 0;
}

static int
l_world_closegarage(lua_State *L)
{
	CGarages::CloseGarage((int16)luaL_checkinteger(L, 1));
	return 0;
}

static int
l_world_isgarageopen(lua_State *L)
{
	lua_pushboolean(L, CGarages::IsGarageOpen((int16)luaL_checkinteger(L, 1)));
	return 1;
}

static int
l_world_isgarageclosed(lua_State *L)
{
	lua_pushboolean(L, CGarages::IsGarageClosed((int16)luaL_checkinteger(L, 1)));
	return 1;
}

// CLEAR_AREA: fires, projectiles and the rest of the moving stuff around the
// coordinate, out to the radius. A z at or below the map floor is the ground.
static int
l_world_cleararea(lua_State *L)
{
	CVector pos;
	pos.x = (float)luaL_checknumber(L, 1);
	pos.y = (float)luaL_checknumber(L, 2);
	pos.z = (float)luaL_checknumber(L, 3);
	if (pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	CWorld::ClearExcitingStuffFromArea(pos, (float)luaL_checknumber(L, 4), Flag(L, 5));
	return 0;
}

static int
l_world_clearareaofcars(lua_State *L)
{
	float infX = (float)luaL_checknumber(L, 1);
	float infY = (float)luaL_checknumber(L, 2);
	float infZ = (float)luaL_checknumber(L, 3);
	float supX = (float)luaL_checknumber(L, 4);
	float supY = (float)luaL_checknumber(L, 5);
	float supZ = (float)luaL_checknumber(L, 6);
	if (infX > supX) {
		infX = supX;
		supX = (float)luaL_checknumber(L, 1);
	}
	if (infY > supY) {
		infY = supY;
		supY = (float)luaL_checknumber(L, 2);
	}
	if (infZ > supZ) {
		infZ = supZ;
		supZ = (float)luaL_checknumber(L, 3);
	}
	CWorld::ClearCarsFromArea(infX, infY, infZ, supX, supY, supZ);
	return 0;
}

static int
l_world_setrotatinggaragedoor(lua_State *L)
{
	CGarages::SetGarageDoorToRotate((int16)luaL_checkinteger(L, 1));
	return 0;
}

static int
l_world_hasimportgarageslotbeenfilled(lua_State *L)
{
	lua_pushboolean(L, CGarages::HasImportExportGarageCollectedThisCar(
		(int16)luaL_checkinteger(L, 1), (int8)(luaL_checkinteger(L, 2) - 1)));
	return 1;
}

// IS_COLLISION_IN_MEMORY: whether the level the opcode names is the one whose
// collision is loaded.
static int
l_world_iscollisioninmemory(lua_State *L)
{
	lua_pushboolean(L, CCollision::ms_collisionInMemory == (eLevelName)luaL_checkinteger(L, 1));
	return 1;
}

// -------------------------------------------------------------------- camera

static int
l_camera_setzoom(lua_State *L)
{
	float zoom = (float)luaL_checknumber(L, 1);
	if (TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_FOLLOWPED)
		TheCamera.SetZoomValueFollowPedScript(zoom);
	else if (TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_CAM_ON_A_STRING)
		TheCamera.SetZoomValueCamStringScript(zoom);
	return 0;
}

static int
l_camera_nospecialforthisgarage(lua_State *L)
{
	CGarages::SetLeaveCameraForThisGarage((int16)luaL_checkinteger(L, 1));
	return 0;
}

// ------------------------------------------------------------------- weapons

// CREATE_PICKUP_WITH_AMMO: a pickup with the given type and amount at the
// coordinate, and its handle. A z at or below the map floor gets the pickup
// placement offset. The model may be a script's negative special-model id, which
// is the same lookup a converted script's model argument takes: the slot the id
// names, by name (LuaScriptModelSlot).
static int
l_weapons_createpickupwithammo(lua_State *L)
{
	int32 model = LuaScriptModelSlot((int16)luaL_checkinteger(L, 1));
	int32 type = (int32)luaL_checkinteger(L, 2);
	int32 ammo = (int32)luaL_checkinteger(L, 3);
	CVector pos;
	pos.x = (float)luaL_checknumber(L, 4);
	pos.y = (float)luaL_checknumber(L, 5);
	pos.z = (float)luaL_checknumber(L, 6);
	if (pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y) + PICKUP_PLACEMENT_OFFSET;
	lua_pushinteger(L, CPickups::GenerateNewOne(pos, model, type, ammo));
	return 1;
}

// -------------------------------------------------------------------- script

static int
l_script_hasresprayhappened(lua_State *L)
{
	lua_pushboolean(L, CGarages::HasResprayHappened((int16)luaL_checkinteger(L, 1)));
	return 1;
}

static int
l_script_setfreeresprays(lua_State *L)
{
	CGarages::SetFreeResprays(Flag(L, 1) != 0);
	return 0;
}

static int
l_script_playmissionpassedtune(lua_State *L)
{
	DMAudio.ChangeMusicMode(MUSICMODE_FRONTEND);
	DMAudio.PlayFrontEndTrack((int32)luaL_checkinteger(L, 1) + STREAMED_SOUND_MISSION_COMPLETED - 1, FALSE);
	return 0;
}

static int
l_script_removeroute(lua_State *L)
{
	CRouteNode::RemoveRoute((int32)luaL_checkinteger(L, 1));
	return 0;
}

static int
l_script_switchrubbish(lua_State *L)
{
	CRubbish::SetVisibility(Flag(L, 1) != 0);
	return 0;
}

// SWITCH_WORLD_PROCESSING: 0 turns the cutscene-only world on, which is the
// inversion the opcode had.
static int
l_script_switchworldprocessing(lua_State *L)
{
	CWorld::bProcessCutsceneOnly = luaL_checkinteger(L, 1) == 0;
	return 0;
}

// SCRIPT_NAME: the command named the script thread that ran it, and that
// thread is Lua's now (scheduler.setName); the C++ name was a field of the
// throwaway script object a command ran on, so there is nothing left to set.
static int
l_script_scriptname(lua_State *L)
{
	(void)L;
	return 0;
}

// SAVE_*_TO_DEBUG_FILE: the C++ bodies are a TODO and a `return 0`. The number
// is not written anywhere, so these stay nothing.
static int
l_script_saveinttodebugfile(lua_State *L)
{
	(void)L;
	return 0;
}

static int
l_script_savefloattodebugfile(lua_State *L)
{
	(void)L;
	return 0;
}

static int
l_script_savenewlinetodebugfile(lua_State *L)
{
	(void)L;
	return 0;
}

// IS_POINT_OBSCURED_BY_A_MISSION_ENTITY: a cube of the given half-size around
// the point, and whether a mission entity is inside it.
static int
l_script_ispointobscuredbymissionentity(lua_State *L)
{
	float x = (float)luaL_checknumber(L, 1);
	float y = (float)luaL_checknumber(L, 2);
	float z = (float)luaL_checknumber(L, 3);
	float halfX = (float)luaL_checknumber(L, 4);
	float halfY = (float)luaL_checknumber(L, 5);
	float halfZ = (float)luaL_checknumber(L, 6);
	float infX = x - halfX;
	float supX = x + halfX;
	float infY = y - halfY;
	float supY = y + halfY;
	float infZ = z - halfZ;
	float supZ = z + halfZ;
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
	if (infZ > supZ) {
		float tmp = infZ;
		infZ = supZ;
		supZ = tmp;
	}
	int16 total;
	CWorld::FindMissionEntitiesIntersectingCube(CVector(infX, infY, infZ), CVector(supX, supY, supZ), &total, 2, nil, true, true, true);
	lua_pushboolean(L, total > 0);
	return 1;
}

// IS_ICECREAM_JINGLE_ON: the siren or alarm of the vehicle the opcode is asked
// about. The body's assert that it is Mr. Whoopee was a debug check, not a
// condition: a mod that uses the flag on another car still gets its answer.
static int
l_script_isicecreamjingle(lua_State *L)
{
	lua_pushboolean(L, VehicleAt(L, 1)->m_bSirenOrAlarm);
	return 1;
}

// DISPLAY_ONSCREEN_COUNTER_WITH_STRING: a counter for a variable slot, drawn
// as a number or a bar, with the text its key names under it. The counter owns
// its number now, so the value to show is the fourth argument.
static int
l_script_displayonscreencounterwithstring(lua_State *L)
{
	int32 var = (int32)luaL_checkinteger(L, 1);
	int32 flag = (int32)luaL_checkinteger(L, 2);
	char key[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 3, key);
	int32 value = (int32)luaL_optinteger(L, 4, 0);
	CUserDisplay::OnscnTimer.AddCounter(var, value, flag, key, 0);
	return 0;
}

// ACTIVATE_SAVE_MENU: the save point count, the hook a mod can answer, and the
// menu.
static int
l_script_activatesavemenu(lua_State *L)
{
	(void)L;
	CStats::SafeHouseVisits++;
	// a script asks a hook before the screen comes up, so a mod can react
	EmitHook("savePoint");
	FrontEndMenuManager.m_bActivateSaveMenu = true;
	FindPlayerPed()->SetMoveSpeed(0.0f, 0.0f, 0.0f);
	FindPlayerPed()->SetTurnSpeed(0.0f, 0.0f, 0.0f);
	return 0;
}

// START_DRUG_RUN / START_DRUG_DROP_OFF: the plane the two halves of the drug
// mission wait for, brought in.
static int
l_script_startdrugrun(lua_State *L)
{
	(void)L;
	CPlane::CreateIncomingCesna();
	return 0;
}

static int
l_script_startdrugdropoff(lua_State *L)
{
	(void)L;
	CPlane::CreateDropOffCesna();
	return 0;
}

static int
l_script_hasdrugrunbeencompleted(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, CPlane::HasCesnaLanded());
	return 1;
}

// INDUSTRIAL_PASSED / COMMERCIAL_PASSED / SUBURBAN_PASSED: the three district
// flags. The bridge opens on the commercial one and the audio starts asking
// about it there, so the flag is a yes and not a count: nothing reads a number.
static int
l_script_industrialpassed(lua_State *L)
{
	(void)L;
	CStats::IndustrialPassed = 1;
	return 0;
}

static int
l_script_commercialpassed(lua_State *L)
{
	(void)L;
	CStats::CommercialPassed = 1;
	return 0;
}

static int
l_script_suburbanpassed(lua_State *L)
{
	(void)L;
	CStats::SuburbanPassed = 1;
	return 0;
}

// START_KILL_FRENZY_HEADSHOT: a frenzy that only counts head shots. The key
// names its line; the eight numbers are the weapon, the time, the kills, three
// models and the sound flag.
static int
l_script_startkillfrenzyheadshot(lua_State *L)
{
	char key[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, key);
	int32 weapon = (int32)luaL_checkinteger(L, 2);
	int32 time = (int32)luaL_checkinteger(L, 3);
	int32 kills = (int32)luaL_checkinteger(L, 4);
	int32 model0 = (int32)luaL_checkinteger(L, 5);
	int32 model1 = (int32)luaL_checkinteger(L, 6);
	int32 model2 = (int32)luaL_checkinteger(L, 7);
	int32 model3 = (int32)luaL_checkinteger(L, 8);
	bool sound = Flag(L, 9) != 0;
	CDarkel::StartFrenzy((eWeaponType)weapon, time, (uint16)kills, model0, TheText.Get(key),
		model1, model2, model3, sound, true);
	return 0;
}

// ACTIVATE_MILITARY_CRANE: the crane that lifts cars out of the area, which is
// the two corners, the drop off point, the heading in degrees, the two
// positions and the two flags the body fixed: not a crusher, and military.
static int
l_script_activatemilitarycrane(lua_State *L)
{
	float posX = (float)luaL_checknumber(L, 1);
	float posY = (float)luaL_checknumber(L, 2);
	float infX = (float)luaL_checknumber(L, 3);
	float infY = (float)luaL_checknumber(L, 4);
	float supX = (float)luaL_checknumber(L, 5);
	float supY = (float)luaL_checknumber(L, 6);
	float dropX = (float)luaL_checknumber(L, 7);
	float dropY = (float)luaL_checknumber(L, 8);
	float dropZ = (float)luaL_checknumber(L, 9);
	float heading = (float)luaL_checknumber(L, 10);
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
	CCranes::ActivateCrane(infX, supX, infY, supY, dropX, dropY, dropZ,
		DEGTORAD(heading), false, true, posX, posY);
	return 0;
}

// SET_MOTION_BLUR: the amount, and the four zeroes the body passed for the
// colour.
static int
l_script_setmotionblur(lua_State *L)
{
	TheCamera.SetMotionBlur(0, 0, 0, 0, (int32)luaL_checkinteger(L, 1));
	return 0;
}

// SWITCH_ROADS_ON_ANGLED / OFF: the same path switch as the ped one, over the
// car nodes.
static int
l_script_switchroadsonangled(lua_State *L)
{
	SwitchAngledRoads(L, 1, 1);
	return 0;
}

static int
l_script_switchroadsoffangled(lua_State *L)
{
	SwitchAngledRoads(L, 1, 0);
	return 0;
}

// ------------------------------------------------------------------- objects

// ROTATE_OBJECT: turn the object towards the heading by at most the amount,
// and answer whether it arrived. With the collision check on, nothing moves
// when the new position would put the collision box into something.
static int
l_objects_rotate(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	float heading = LimitAngleOnCircle(
		RADTODEG(Atan2(-object->GetForward().x, object->GetForward().y)));
	float headingTarget = (float)luaL_checknumber(L, 2);
#ifdef FIX_BUGS
	float rotateBy = (float)luaL_checknumber(L, 3) * CTimer::GetTimeStepFix();
#else
	float rotateBy = (float)luaL_checknumber(L, 3);
#endif
	if (headingTarget == heading) { // using direct comparasion here is fine
		lua_pushboolean(L, true);
		return 1;
	}
	float angleClockwise = LimitAngleOnCircle(headingTarget - heading);
	float angleCounterclockwise = LimitAngleOnCircle(heading - headingTarget);
	float newHeading;
	if (angleClockwise < angleCounterclockwise)
		newHeading = rotateBy < angleClockwise ? heading + rotateBy : headingTarget;
	else
		newHeading = rotateBy < angleCounterclockwise ? heading - rotateBy : headingTarget;
	bool obstacleInPath = false;
	if (Flag(L, 4)) {
		CVector pos = object->GetPosition();
		CMatrix tmp_matrix;
		tmp_matrix.SetRotateZ(DEGTORAD(newHeading));
		tmp_matrix.GetPosition() += pos;
		CColModel* pColModel = object->GetColModel();
		CVector cp1 = tmp_matrix * pColModel->boundingBox.min;
		CVector cp2 = tmp_matrix * CVector(pColModel->boundingBox.max.x, pColModel->boundingBox.min.y, pColModel->boundingBox.min.z);
		CVector cp3 = tmp_matrix * CVector(pColModel->boundingBox.min.x, pColModel->boundingBox.max.y, pColModel->boundingBox.min.z);
		CVector cp4 = tmp_matrix * CVector(pColModel->boundingBox.min.x, pColModel->boundingBox.min.y, pColModel->boundingBox.max.z);
		int16 collisions;
		CWorld::FindObjectsIntersectingAngledCollisionBox(pColModel->boundingBox, tmp_matrix, pos,
			Min(cp1.x, Min(cp2.x, Min(cp3.x, cp4.x))),
			Min(cp1.y, Min(cp2.y, Min(cp3.y, cp4.y))),
			Max(cp1.x, Max(cp2.x, Max(cp3.x, cp4.x))),
			Max(cp1.y, Max(cp2.y, Max(cp3.y, cp4.y))),
			&collisions, 2, nil, false, true, true, false, false);
		if (collisions > 0)
			obstacleInPath = true;
	}
	if (obstacleInPath) {
		lua_pushboolean(L, true);
		return 1;
	}
	object->SetHeading(DEGTORAD(newHeading));
	object->GetMatrix().UpdateRW();
	object->UpdateRwFrame();
	lua_pushboolean(L, newHeading == headingTarget); // using direct comparasion here is fine
	return 1;
}

// The script that moves an object with SLIDE_OBJECT instead of
// SET_OBJECT_POSITION assumes the slide takes exactly one frame, which is only
// true without the time step. The check is the one the body had.
static bool
SlideObjectUsedWrongByScript(const CVector& posTarget, const CVector& slideBy)
{
	if (posTarget == CVector(-559.476f, 784.807f, 23.279f) && slideBy == CVector(0.0f, 10.0f, 0.0f))
		return true; // G-Spotlight bottom elevator, east side
	if (posTarget == CVector(-559.476f, 779.64f, 23.279f) && slideBy == CVector(0.0f, 10.0f, 0.0f))
		return true; // G-Spotlight bottom elevator, west side
	if (posTarget == CVector(-553.563f, 790.595f, 97.917f) && slideBy == CVector(0.0f, 10.0f, 0.0f))
		return true; // G-Spotlight top elevator, east side
	if (posTarget == CVector(-553.563f, 785.427f, 97.917f) && slideBy == CVector(0.0f, 10.0f, 0.0f))
		return true; // G-Spotlight top elevator, west side
	if (posTarget == CVector(-866.689f, -572.095f, 15.573f) && slideBy == CVector(0.0f, 0.0f, 4.5f))
		return true; // Cherry Popper garage door
	return false;
}

// SLIDE_OBJECT: move the object towards the coordinate by at most the amount
// on each axis, and answer whether it arrived. The collision check is the same
// cube sweep as ROTATE_OBJECT's, with the moved box.
static int
l_objects_slide(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVector posTarget;
	posTarget.x = (float)luaL_checknumber(L, 2);
	posTarget.y = (float)luaL_checknumber(L, 3);
	posTarget.z = (float)luaL_checknumber(L, 4);
	CVector slideBy;
	slideBy.x = (float)luaL_checknumber(L, 5);
	slideBy.y = (float)luaL_checknumber(L, 6);
	slideBy.z = (float)luaL_checknumber(L, 7);
	CVector pos = object->GetPosition();
#ifdef FIX_BUGS
	// the check is a hack for original script, where some objects are moved
	// via SLIDE_OBJECT instead of SET_OBJECT_POSITION
	// assuming the slide will take exactly one frame, which is true
	// only without accounting time step (which is a bug)
	if (!SlideObjectUsedWrongByScript(posTarget, slideBy))
		slideBy *= CTimer::GetTimeStepFix();
#endif
	if (posTarget == pos) { // using direct comparasion here is fine
		lua_pushboolean(L, true);
		return 1;
	}
	CVector posDiff = pos - posTarget;
	CVector newPosition;
	if (posDiff.x < 0)
		newPosition.x = -posDiff.x < slideBy.x ? posTarget.x : pos.x + slideBy.x;
	else
		newPosition.x = posDiff.x < slideBy.x ? posTarget.x : pos.x - slideBy.x;
	if (posDiff.y < 0)
		newPosition.y = -posDiff.y < slideBy.y ? posTarget.y : pos.y + slideBy.y;
	else
		newPosition.y = posDiff.y < slideBy.y ? posTarget.y : pos.y - slideBy.y;
	if (posDiff.z < 0)
		newPosition.z = -posDiff.z < slideBy.z ? posTarget.z : pos.z + slideBy.z;
	else
		newPosition.z = posDiff.z < slideBy.z ? posTarget.z : pos.z - slideBy.z;
	bool obstacleInPath = false;
	if (Flag(L, 8)) {
		CMatrix tmp_matrix = object->GetMatrix();
		tmp_matrix.GetPosition() = newPosition;
		CColModel* pColModel = object->GetColModel();
		CVector cp1 = tmp_matrix * pColModel->boundingBox.min;
		CVector cp2 = tmp_matrix * CVector(pColModel->boundingBox.max.x, pColModel->boundingBox.min.y, pColModel->boundingBox.min.z);
		CVector cp3 = tmp_matrix * CVector(pColModel->boundingBox.min.x, pColModel->boundingBox.max.y, pColModel->boundingBox.min.z);
		CVector cp4 = tmp_matrix * CVector(pColModel->boundingBox.min.x, pColModel->boundingBox.min.y, pColModel->boundingBox.max.z);
		int16 collisions;
		CWorld::FindObjectsIntersectingAngledCollisionBox(pColModel->boundingBox, tmp_matrix, newPosition,
			Min(cp1.x, Min(cp2.x, Min(cp3.x, cp4.x))),
			Min(cp1.y, Min(cp2.y, Min(cp3.y, cp4.y))),
			Max(cp1.x, Max(cp2.x, Max(cp3.x, cp4.x))),
			Max(cp1.y, Max(cp2.y, Max(cp3.y, cp4.y))),
			&collisions, 2, nil, false, true, true, false, false);
		if (collisions > 0)
			obstacleInPath = true;
	}
	if (obstacleInPath) {
		lua_pushboolean(L, true);
		return 1;
	}
	object->Teleport(newPosition);
	lua_pushboolean(L, newPosition == posTarget); // using direct comparasion here is fine
	return 1;
}

static int
l_objects_placerelativetocar(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVehicle *vehicle = VehicleAt(L, 2);
	CVector offset;
	offset.x = (float)luaL_checknumber(L, 3);
	offset.y = (float)luaL_checknumber(L, 4);
	offset.z = (float)luaL_checknumber(L, 5);
	CPhysical::PlacePhysicalRelativeToOtherPhysical(vehicle, object, offset);
	return 0;
}

// MAKE_OBJECT_TARGETTABLE: the object goes on the player's target list, by its
// pool slot.
static int
l_objects_maketargettable(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	ObjectAt(L, 1);
	CPlayerPed *player = CWorld::Players[CWorld::PlayerInFocus].m_pPed;
	if(player == nil)
		luaL_error(L, "objects.makeTargettable: the player has no ped");
	player->MakeObjectTargettable(handle);
	return 0;
}

// SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE: the nearest object of the model to
// the coordinate, out to the range, shown or hidden, and remembered in the
// invisibility swap list.
static int
l_objects_setvisibilityofclosestoftype(lua_State *L)
{
	CVector pos;
	pos.x = (float)luaL_checknumber(L, 1);
	pos.y = (float)luaL_checknumber(L, 2);
	pos.z = (float)luaL_checknumber(L, 3);
	if (pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	float range = (float)luaL_checknumber(L, 4);
	int32 mi = LuaScriptModelSlot((int32)luaL_checkinteger(L, 5));
	bool visible = Flag(L, 6) != 0;
	int16 total;
	CEntity* apEntities[16];
	CWorld::FindObjectsOfTypeInRange(mi, pos, range, true, &total, 16, apEntities, true, false, false, true, true);
	if (total == 0)
		CWorld::FindObjectsOfTypeInRangeSectorList(mi, CWorld::GetBigBuildingList(LEVEL_GENERIC), pos, range, true, &total, 16, apEntities);
	if (total == 0)
		CWorld::FindObjectsOfTypeInRangeSectorList(mi, CWorld::GetBigBuildingList(CTheZones::GetLevelFromPosition(&pos)), pos, range, true, &total, 16, apEntities);
	CEntity* pClosestEntity = nil;
	float min_dist = 2.0f * range;
	for (int i = 0; i < total; i++) {
		float dist = (apEntities[i]->GetPosition() - pos).Magnitude();
		if (dist < min_dist) {
			min_dist = dist;
			pClosestEntity = apEntities[i];
		}
	}
	if (pClosestEntity) {
		pClosestEntity->bIsVisible = visible;
		CTheScripts::AddToInvisibilitySwapArray(pClosestEntity, visible);
	}
	return 0;
}

static int
l_objects_hasbeendamaged(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	lua_pushboolean(L, object->bRenderDamaged || !object->bIsVisible);
	return 1;
}

static int
l_objects_setvelocity(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVector speed;
	speed.x = (float)luaL_checknumber(L, 2);
	speed.y = (float)luaL_checknumber(L, 3);
	speed.z = (float)luaL_checknumber(L, 4);
	object->SetMoveSpeed(speed * METERS_PER_SECOND_TO_GAME_SPEED);
	return 0;
}

static int
l_objects_addtovelocity(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVector speed;
	speed.x = (float)luaL_checknumber(L, 2);
	speed.y = (float)luaL_checknumber(L, 3);
	speed.z = (float)luaL_checknumber(L, 4);
	object->AddToMoveSpeed(speed * METERS_PER_SECOND_TO_GAME_SPEED);
	return 0;
}

static int
l_objects_setcollision(lua_State *L)
{
	ObjectAt(L, 1)->bUsesCollision = Flag(L, 2) != 0;
	return 0;
}

// SET_OBJECT_DYNAMIC: a dynamic object is out of the static list and on the
// moving one, and the other way round. Only a change does anything.
static int
l_objects_setdynamic(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	if (Flag(L, 2)) {
		if (object->bIsStatic) {
			object->SetIsStatic(false);
			object->AddToMovingList();
		}
	}
	else {
		if (!object->bIsStatic) {
			object->SetIsStatic(true);
			object->RemoveFromMovingList();
		}
	}
	return 0;
}

// DOES_OBJECT_EXIST: whatever the pool holds in that slot. A handle that is not
// an index answers no, where the body read the pool flags unchecked.
static int
l_objects_doesexist(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	lua_pushboolean(L, handle >= 0 && CPools::GetObjectPool()->GetAt(handle) != nil);
	return 1;
}

static int
l_objects_flashhud(lua_State *L)
{
	CHud::m_ItemToFlash = (int16)luaL_checkinteger(L, 1);
	return 0;
}

// ------------------------------------------------------------------------ fx

// ADD_MOVING_PARTICLE_EFFECT: a particle object from one point to another. A
// smoke trail carries its colour; every other type is black and transparent.
static int
l_fx_addmovingparticleeffect(lua_State *L)
{
	eParticleObjectType type = (eParticleObjectType)luaL_checkinteger(L, 1);
	CVector pos;
	pos.x = (float)luaL_checknumber(L, 2);
	pos.y = (float)luaL_checknumber(L, 3);
	pos.z = (float)luaL_checknumber(L, 4);
	CVector target;
	target.x = (float)luaL_checknumber(L, 5);
	target.y = (float)luaL_checknumber(L, 6);
	target.z = (float)luaL_checknumber(L, 7);
	float size = Max(0.0f, (float)luaL_checknumber(L, 8));
	if (pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	RwRGBA color;
	if (type == POBJECT_SMOKE_TRAIL){
		color.alpha = -1;
		color.red = (uint8)luaL_checkinteger(L, 9);
		color.green = (uint8)luaL_checkinteger(L, 10);
		color.blue = (uint8)luaL_checkinteger(L, 11);
	}else{
		color.alpha = color.red = color.blue = color.green = 0;
	}
	int32 param = (int32)luaL_checkinteger(L, 12);
	CParticleObject::AddObject(type, pos, target, size, param, color, 1);
	return 0;
}

// REMOVE_PARTICLE_EFFECTS_IN_AREA: every particle object inside the box, from
// both lists. The next pointer is read before the object goes, because removal
// unlinks it.
static int
l_fx_removeparticleeffectsinarea(lua_State *L)
{
	float x1 = (float)luaL_checknumber(L, 1);
	float y1 = (float)luaL_checknumber(L, 2);
	float z1 = (float)luaL_checknumber(L, 3);
	float x2 = (float)luaL_checknumber(L, 4);
	float y2 = (float)luaL_checknumber(L, 5);
	float z2 = (float)luaL_checknumber(L, 6);
	CParticleObject* tmp = CParticleObject::pCloseListHead;
	while (tmp) {
		CParticleObject* next = tmp->m_pNext;
		if (tmp->IsWithinArea(x1, y1, z1, x2, y2, z2))
			tmp->RemoveObject();
		tmp = next;
	}
	tmp = CParticleObject::pFarListHead;
	while (tmp) {
		CParticleObject* next = tmp->m_pNext;
		if (tmp->IsWithinArea(x1, y1, z1, x2, y2, z2))
			tmp->RemoveObject();
		tmp = next;
	}
	return 0;
}

// IS_EXPLOSION_IN_AREA: an explosion of the type inside the box, whose two
// corners are sorted first because the test wants a minimum and a maximum.
static int
l_fx_isexplosioninarea(lua_State *L)
{
	eExplosionType type = (eExplosionType)luaL_checkinteger(L, 1);
	float infX = (float)luaL_checknumber(L, 2);
	float infY = (float)luaL_checknumber(L, 3);
	float infZ = (float)luaL_checknumber(L, 4);
	float supX = (float)luaL_checknumber(L, 5);
	float supY = (float)luaL_checknumber(L, 6);
	float supZ = (float)luaL_checknumber(L, 7);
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
	if (infZ > supZ) {
		float tmp = infZ;
		infZ = supZ;
		supZ = tmp;
	}
	lua_pushboolean(L, CExplosion::TestForExplosionInArea(type, infX, supX, infY, supY, infZ, supZ));
	return 1;
}

// IS_EXPLOSION_IN_ZONE: the same question over the whole of a named navigation
// zone. A label the zone table does not know is no zone, so there is nothing in
// it.
static int
l_fx_isexplosioninzone(lua_State *L)
{
	eExplosionType type = (eExplosionType)luaL_checkinteger(L, 1);
	char zone[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 2, zone);
	int zone_id = CTheZones::FindZoneByLabelAndReturnIndex(zone, ZONE_DEFAULT);
	if (zone_id < 0) {
		printf("Couldn't find zone - %s\n", zone);
		lua_pushboolean(L, false);
		return 1;
	}
	CZone *pZone = CTheZones::GetNavigationZone(zone_id);
	lua_pushboolean(L, CExplosion::TestForExplosionInArea(type,
		pZone->minx, pZone->maxx, pZone->miny, pZone->maxy, pZone->minz, pZone->maxz));
	return 1;
}

// ---------------------------------------------------------------- streaming

// START_CHASE_SCENE / STOP_CHASE_SCENE: the recorded chase a mission plays back.
// Setting one up frees the world's models and stops the clock while it does,
// which is what the opcode wrapped the recording in.
static int
l_streaming_startchasescene(lua_State *L)
{
	float length = (float)luaL_checknumber(L, 1);
	CTimer::Suspend();
	CStreaming::DeleteAllRwObjects();
	CRecordDataForChase::StartChaseScene(length);
	CTimer::Resume();
	return 0;
}

static int
l_streaming_stopchasescene(lua_State *L)
{
	(void)L;
	CRecordDataForChase::CleanUpChaseScene();
	return 0;
}

static int
l_streaming_loadallmodelsnow(lua_State *L)
{
	(void)L;
#ifdef FIX_BUGS
	CTimer::Suspend();
#else
	CTimer::Stop();
#endif
	CStreaming::LoadAllRequestedModels(false);
#ifdef FIX_BUGS
	CTimer::Resume();
#else
	CTimer::Update();
#endif
	return 0;
}

// LOAD_SPRITE: the slot the script names is one-based, and its texture is a
// lower case name in the script dictionary.
static int
l_streaming_loadsprite(lua_State *L)
{
	int32 sprite = (int32)luaL_checkinteger(L, 1) - 1;
	char str[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 2, str);
	for (int i = 0; i < KEY_LENGTH_IN_SCRIPT; i++)
		str[i] = tolower(str[i]);
	int slot = CTxdStore::FindTxdSlot("script");
	CTxdStore::PushCurrentTxd();
	CTxdStore::SetCurrentTxd(slot);
	CTheScripts::ScriptSprites[sprite].SetTexture(str);
	CTxdStore::PopCurrentTxd();
	return 0;
}

// SWITCH_STREAMING: 0 turns streaming off, the inversion the opcode had.
static int
l_streaming_switchstreaming(lua_State *L)
{
	CStreaming::ms_disableStreaming = luaL_checkinteger(L, 1) == 0;
	return 0;
}

// SWAP_NEAREST_BUILDING_MODEL: the nearest building of the first model inside
// the radius keeps its place but takes the second model, and the swap is
// remembered so the mission cleanup can put it back.
static int
l_streaming_swapnearestbuilding(lua_State *L)
{
	CVector pos;
	pos.x = (float)luaL_checknumber(L, 1);
	pos.y = (float)luaL_checknumber(L, 2);
	pos.z = (float)luaL_checknumber(L, 3);
	if (pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	float radius = (float)luaL_checknumber(L, 4);
	int mi1 = LuaScriptModelSlot((int32)luaL_checkinteger(L, 5));
	int mi2 = LuaScriptModelSlot((int32)luaL_checkinteger(L, 6));
	int16 total;
	CEntity* apEntities[16];
	CWorld::FindObjectsOfTypeInRange(mi1, pos, radius, true, &total, 16, apEntities, true, false, false, false, false);
	if (total == 0)
		CWorld::FindObjectsOfTypeInRangeSectorList(mi1, CWorld::GetBigBuildingList(LEVEL_GENERIC), pos, radius, true, &total, 16, apEntities);
	if (total == 0)
		CWorld::FindObjectsOfTypeInRangeSectorList(mi1, CWorld::GetBigBuildingList(CTheZones::GetLevelFromPosition(&pos)), pos, radius, true, &total, 16, apEntities);
	CEntity* pClosestEntity = nil;
	float min_dist = 2.0f * radius;
	for (int i = 0; i < total; i++) {
		float dist = (apEntities[i]->GetPosition() - pos).Magnitude();
		if (dist < min_dist) {
			min_dist = dist;
			pClosestEntity = apEntities[i];
		}
	}
	if (!pClosestEntity) {
		printf("Failed to find building\n");
		return 0;
	}
	CBuilding* pReplacedBuilding = ((CBuilding*)pClosestEntity);
	pReplacedBuilding->ReplaceWithNewModel(mi2);
	CTheScripts::AddToBuildingSwapArray(pReplacedBuilding, mi1, mi2);
	return 0;
}

static int
l_streaming_setwantedmultiplier(lua_State *L)
{
	FindPlayerPed()->m_pWanted->m_fCrimeSensitivity = (float)luaL_checknumber(L, 1);
	return 0;
}

// ------------------------------------------------------------------ messages

// PRINT_WITH_2_NUMBERS_BIG: a big message with two numbers, and the style the
// opcode hands over one lower.
static int
l_messages_printwith2numbersbig(lua_State *L)
{
	char key[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, key);
	int32 first = (int32)luaL_checkinteger(L, 2);
	int32 second = (int32)luaL_checkinteger(L, 3);
	int32 time = (int32)luaL_checkinteger(L, 4);
	int32 style = (int32)luaL_checkinteger(L, 5);
	CMessages::AddBigMessageWithNumber(TheText.Get(key), time, style - 1, first, second, -1, -1, -1, -1);
	return 0;
}

// PRINT_STRING_IN_STRING_NOW: a text line with another line put into it. The
// two keys are both arguments here, which is what the opcode's own call had;
// the bridge that handed a command one key could not before.
static int
l_messages_printstringinstringnow(lua_State *L)
{
	char sourceKey[KEY_LENGTH_IN_SCRIPT];
	char stringKey[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, sourceKey);
	TextKey(L, 2, stringKey);
	int32 time = (int32)luaL_checkinteger(L, 3);
	int32 flag = (int32)luaL_checkinteger(L, 4);
	CMessages::AddMessageJumpQWithString(TheText.Get(sourceKey), time, flag, TheText.Get(stringKey));
	return 0;
}

// LOAD_TEXTURE_DICTIONARY: the script's texture dictionary, which lives beside
// the models as <name>.txd. A missing slot is made, and the load is referenced.
static int
l_messages_loadtexturedictionary(lua_State *L)
{
	char name[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, name);
	char str[52];
	strcpy(str, "models\\");
	strncpy(str + sizeof("models\\"), name, KEY_LENGTH_IN_SCRIPT);
	strcat(str, ".txd");
	int slot = CTxdStore::FindTxdSlot("script");
	if (slot == -1)
		slot = CTxdStore::AddTxdSlot("script");
	CTxdStore::LoadTxd(slot, str);
	CTxdStore::AddRef(slot);
	return 0;
}

static int
l_messages_removetexturedictionary(lua_State *L)
{
	(void)L;
	CTheScripts::RemoveScriptTextureDictionary();
	return 0;
}

static int
l_messages_clearthisprint(lua_State *L)
{
	char key[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, key);
	CMessages::ClearThisPrint(TheText.Get(key));
	return 0;
}

static int
l_messages_clearthisbigprint(lua_State *L)
{
	char key[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, key);
	CMessages::ClearThisBigPrint(TheText.Get(key));
	return 0;
}

static int
l_messages_policeradio(lua_State *L)
{
	DMAudio.PlaySuspectLastSeen((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3));
	return 0;
}

// PRINT_HELP: the one help line of the moment. The four mouse-look keys are
// swallowed when the third person mouse camera is on, because the keys are the
// mouse's there, which is the body's own check.
static int
l_messages_printhelp(lua_State *L)
{
	char key[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, key);
	if (CCamera::m_bUseMouse3rdPerson && (
		strcmp(key, "HELP15") == 0 ||
		strcmp(key, "GUN_2A") == 0 ||
		strcmp(key, "GUN_2C") == 0 ||
		strcmp(key, "GUN_2D") == 0)) {
		return 0;
	}
	CHud::SetHelpMessage(TheText.Get(key), false);
	return 0;
}

static int
l_messages_clearhelp(lua_State *L)
{
	(void)L;
	CHud::SetHelpMessage(nil, false);
	return 0;
}

// PRINT_WITH_3..6_NUMBERS_BIG: a big message with three to six numbers in it.
// The numbers come first, then the time and the style, which the opcode hands
// over one lower. The placeholders a form does not use are the -1s the body
// passed.
static void
PrintBigWithNumbers(lua_State *L, int numbers)
{
	char key[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, key);
	int32 number[6];
	for (int i = 0; i < 6; i++)
		number[i] = i < numbers ? (int32)luaL_checkinteger(L, i + 2) : -1;
	int32 time = (int32)luaL_checkinteger(L, numbers + 2);
	int32 style = (int32)luaL_checkinteger(L, numbers + 3) - 1;
	CMessages::AddBigMessageWithNumber(TheText.Get(key), time, style,
		number[0], number[1], number[2], number[3], number[4], number[5]);
}

static int
l_messages_printwith3numbersbig(lua_State *L)
{
	PrintBigWithNumbers(L, 3);
	return 0;
}

static int
l_messages_printwith4numbersbig(lua_State *L)
{
	PrintBigWithNumbers(L, 4);
	return 0;
}

static int
l_messages_printwith5numbersbig(lua_State *L)
{
	PrintBigWithNumbers(L, 5);
	return 0;
}

static int
l_messages_printwith6numbersbig(lua_State *L)
{
	PrintBigWithNumbers(L, 6);
	return 0;
}

// PRINT_STRING_IN_STRING / _SOON: a text line with another line put into it,
// waiting its turn in the message queue. The engine's queued form is the only
// one there is: the bodies of both opcodes called the same call.
static int
l_messages_printstringinstring(lua_State *L)
{
	char sourceKey[KEY_LENGTH_IN_SCRIPT];
	char stringKey[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 1, sourceKey);
	TextKey(L, 2, stringKey);
	int32 time = (int32)luaL_checkinteger(L, 3);
	int32 flag = (int32)luaL_checkinteger(L, 4);
	CMessages::AddMessageWithString(TheText.Get(sourceKey), time, flag, TheText.Get(stringKey));
	return 0;
}

static int
l_messages_printstringinstringsoon(lua_State *L)
{
	return l_messages_printstringinstring(L);
}

// The phone messages: a phone id and then the keys of the lines, which the
// engine shows in order. A family that has fewer lines passes the rest as nil,
// the way the bodies did.
static void
PhoneMessages(lua_State *L, bool repeated, int lines)
{
	int32 phone = (int32)luaL_checkinteger(L, 1);
	wchar *text[6];
	for (int i = 0; i < 6; i++)
		text[i] = nil;
	for (int i = 0; i < lines; i++) {
		char key[KEY_LENGTH_IN_SCRIPT];
		TextKey(L, i + 2, key);
		text[i] = TheText.Get(key);
	}
	if (repeated)
		gPhoneInfo.SetPhoneMessage_Repeatedly(phone, text[0], text[1], text[2], text[3], text[4], text[5]);
	else
		gPhoneInfo.SetPhoneMessage_JustOnce(phone, text[0], text[1], text[2], text[3], text[4], text[5]);
}

static int
l_messages_set2repeatedphonemessages(lua_State *L)
{
	PhoneMessages(L, true, 2);
	return 0;
}

static int
l_messages_set2phonemessages(lua_State *L)
{
	PhoneMessages(L, false, 2);
	return 0;
}

static int
l_messages_set3repeatedphonemessages(lua_State *L)
{
	PhoneMessages(L, true, 3);
	return 0;
}

static int
l_messages_set3phonemessages(lua_State *L)
{
	PhoneMessages(L, false, 3);
	return 0;
}

static int
l_messages_set4repeatedphonemessages(lua_State *L)
{
	PhoneMessages(L, true, 4);
	return 0;
}

static int
l_messages_set4phonemessages(lua_State *L)
{
	PhoneMessages(L, false, 4);
	return 0;
}

static int
l_messages_set5repeatedphonemessages(lua_State *L)
{
	PhoneMessages(L, true, 5);
	return 0;
}

static int
l_messages_set5phonemessages(lua_State *L)
{
	PhoneMessages(L, false, 5);
	return 0;
}

static int
l_messages_set6repeatedphonemessages(lua_State *L)
{
	PhoneMessages(L, true, 6);
	return 0;
}

static int
l_messages_set6phonemessages(lua_State *L)
{
	PhoneMessages(L, false, 6);
	return 0;
}

// IS_PHONE_DISPLAYING_MESSAGE: whether that phone is on screen with a message.
static int
l_messages_isphonedisplaying(lua_State *L)
{
	lua_pushboolean(L, gPhoneInfo.IsMessageBeingDisplayed((int32)luaL_checkinteger(L, 1)));
	return 1;
}

// ---------------------------------------------------------------------- game

static int
l_game_freezeonscreentimer(lua_State *L)
{
	CUserDisplay::OnscnTimer.m_bDisabled = Flag(L, 1) != 0;
	return 0;
}

// DISPLAY_ONSCREEN_TIMER_WITH_STRING: a clock for a variable slot, counting up
// or down, with the text its key names beside it. The value to start from is
// the fourth argument.
static int
l_game_displayonscreentimerwithstring(lua_State *L)
{
	int32 var = (int32)luaL_checkinteger(L, 1);
	int32 flag = (int32)luaL_checkinteger(L, 2);
	char key[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 3, key);
	int32 value = (int32)luaL_optinteger(L, 4, 0);
	CUserDisplay::OnscnTimer.AddClock(var, value, key, flag != 0);
	return 0;
}

static int
l_game_hassavegamefinished(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, !FrontEndMenuManager.m_bMenuActive && !FrontEndMenuManager.m_bActivateSaveMenu);
	return 1;
}

// IS_NASTY_GAME: the content setting the game was started with.
static int
l_game_isnastygame(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, CGame::nastyGame);
	return 1;
}

// --------------------------------------------------------------------- audio

// The mission audio slots are one-based in the opcode and zero-based in the
// engine, which is the only difference from the engine's own calls.
static int
l_audio_loadmission(lua_State *L)
{
	int32 slot = (int32)luaL_checkinteger(L, 1) - 1;
	char str[KEY_LENGTH_IN_SCRIPT];
	TextKey(L, 2, str);
	for (int i = 0; i < KEY_LENGTH_IN_SCRIPT && str[i]; i++)
		str[i] = tolower(str[i]);
	DMAudio.PreloadMissionAudio((uint8)slot, str);
	return 0;
}

static int
l_audio_hasmissionloaded(lua_State *L)
{
	lua_pushboolean(L, DMAudio.GetMissionAudioLoadingStatus((uint8)(luaL_checkinteger(L, 1) - 1)) == 1);
	return 1;
}

static int
l_audio_playmission(lua_State *L)
{
	DMAudio.PlayLoadedMissionAudio((uint8)(luaL_checkinteger(L, 1) - 1));
	return 0;
}

static int
l_audio_hasmissionfinished(lua_State *L)
{
	lua_pushboolean(L, DMAudio.IsMissionAudioSampleFinished((uint8)(luaL_checkinteger(L, 1) - 1)));
	return 1;
}

static int
l_audio_setmissionposition(lua_State *L)
{
	DMAudio.SetMissionAudioLocation((uint8)(luaL_checkinteger(L, 1) - 1),
		(float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3), (float)luaL_checknumber(L, 4));
	return 0;
}

// ------------------------------------------------------------------- pickups

static int
l_pickups_getcollectable1scollected(lua_State *L)
{
	(void)L;
	lua_pushinteger(L, CWorld::Players[CWorld::PlayerInFocus].m_nCollectedPackages);
	return 1;
}

// --------------------------------------------------------------------- radar

// ADD_BLIP_FOR_PICKUP: a large blip on the pickup's object, and the blip
// handle. The pickup index is the script's own, which is what the body turned
// into a pickup slot.
static int
l_radar_addforpickup(lua_State *L)
{
	CObject* pObject = CPickups::aPickUps[CPickups::GetActualPickupIndex((int32)luaL_checkinteger(L, 1))].m_pObject;
	int handle = CRadar::SetEntityBlip(BLIP_OBJECT, CPools::GetObjectPool()->GetIndex(pObject), 6, BLIP_DISPLAY_BOTH);
	CRadar::ChangeBlipScale(handle, 3);
	lua_pushinteger(L, handle);
	return 1;
}

// ADD_BLIP_FOR_PICKUP_OLD / ADD_SPRITE_BLIP_FOR_PICKUP: the two older forms of
// the pickup blip. The first takes the colour and the display mode, the second
// the sprite; both answer the blip handle.
static int
l_radar_addforpickupold(lua_State *L)
{
	CObject* pObject = CPickups::aPickUps[CPickups::GetActualPickupIndex((int32)luaL_checkinteger(L, 1))].m_pObject;
	int handle = CRadar::SetEntityBlip(BLIP_OBJECT, CPools::GetObjectPool()->GetIndex(pObject),
		(int32)luaL_checkinteger(L, 2), (eBlipDisplay)luaL_checkinteger(L, 3));
	lua_pushinteger(L, handle);
	return 1;
}

static int
l_radar_addspriteforpickup(lua_State *L)
{
	CObject* pObject = CPickups::aPickUps[CPickups::GetActualPickupIndex((int32)luaL_checkinteger(L, 1))].m_pObject;
	int handle = CRadar::SetEntityBlip(BLIP_OBJECT, CPools::GetObjectPool()->GetIndex(pObject), 6, BLIP_DISPLAY_BOTH);
	CRadar::SetBlipSprite(handle, (int32)luaL_checkinteger(L, 2));
	lua_pushinteger(L, handle);
	return 1;
}

// 875 SWITCH_CAR_RADIO: the mode the audio is in, not a station. The VC switch
// had no body; lcs has this one call.
static int
l_vehicles_switchradio(lua_State *L)
{
	DMAudio.ChangeMusicMode((uint8)luaL_checkinteger(L, 1));
	return 0;
}

void
OpenCmdExports3(lua_State *L)
{
	AddCmdExport(L, "vehicles", "switchRadio", l_vehicles_switchradio);

	AddCmdExport(L, "peds", "isInPlayersGroup", l_peds_isinplayersgroup);
	AddCmdExport(L, "peds", "explodeHead", l_peds_explodehead);
	AddCmdExport(L, "peds", "startFire", l_peds_startfire);
	AddCmdExport(L, "peds", "removeElegantly", l_peds_removeelegantly);
	AddCmdExport(L, "peds", "setStayInSamePlace", l_peds_setstayinsameplace);
	AddCmdExport(L, "peds", "setBleeding", l_peds_setbleeding);
	AddCmdExport(L, "peds", "setVisible", l_peds_setvisible);
	AddCmdExport(L, "peds", "setCantBeDraggedOut", l_peds_setcantbedraggedout);
	AddCmdExport(L, "peds", "undress", l_peds_undress);
	AddCmdExport(L, "peds", "dress", l_peds_dress);
	AddCmdExport(L, "peds", "setObjHailTaxi", l_peds_setobjhailtaxi);
	AddCmdExport(L, "peds", "setObjStealAnyCar", l_peds_setobjstealanycar);
	AddCmdExport(L, "peds", "setObjLeaveAnyCar", l_peds_setobjleaveanycar);
	AddCmdExport(L, "peds", "setWaitState", l_peds_setwaitstate);
	AddCmdExport(L, "peds", "isMale", l_peds_ismale);
	AddCmdExport(L, "peds", "addArmour", l_peds_addarmour);
	AddCmdExport(L, "peds", "warpFromCarToCoord", l_peds_warpfromcartocoord);
	AddCmdExport(L, "peds", "warpIntoCar", l_peds_warpintocar);
	AddCmdExport(L, "peds", "storeCarIsInNoSave", l_peds_storecarisin);
	AddCmdExport(L, "peds", "createRandom", l_peds_createrandom);
	AddCmdExport(L, "peds", "setDensityMultiplier", l_peds_setdensitymultiplier);
	AddCmdExport(L, "peds", "forceRandomType", l_peds_forcerandomtype);
	AddCmdExport(L, "peds", "setObjCatchTrain", l_peds_setobjcatchtrain);
	AddCmdExport(L, "peds", "hasSpotted", l_peds_hasspotted);
	AddCmdExport(L, "peds", "setAnimSpeed", l_peds_setanimspeed);
	AddCmdExport(L, "peds", "switchRoadsOnAngled", l_peds_switchroadsonangled);
	AddCmdExport(L, "peds", "switchRoadsOffAngled", l_peds_switchroadsoffangled);

	AddCmdExport(L, "player", "explodeHead", l_player_explodehead);
	AddCmdExport(L, "player", "setNeverGetsTired", l_player_setnevergetstired);
	AddCmdExport(L, "player", "setFastReload", l_player_setfastreload);
	AddCmdExport(L, "player", "setVisible", l_player_setvisible);
	AddCmdExport(L, "player", "addArmour", l_player_addarmour);
	AddCmdExport(L, "player", "warpIntoCar", l_player_warpintocar);
	AddCmdExport(L, "player", "removeAllWeapons", l_player_removeallweapons);
	AddCmdExport(L, "player", "setEveryoneIgnore", l_player_seteveryoneignore);
	AddCmdExport(L, "player", "storeCarIsInNoSave", l_player_storecarisin);
	AddCmdExport(L, "player", "setCameraBehind", l_player_setcamerabehind);
	AddCmdExport(L, "player", "setCameraInFront", l_player_setcamerainfront);
	AddCmdExport(L, "player", "saveFromFires", l_player_savefromfires);
	AddCmdExport(L, "player", "giveDetonator", l_player_givedetonator);

	AddCmdExport(L, "vehicles", "anchor", l_vehicles_anchor);
	AddCmdExport(L, "vehicles", "startFire", l_vehicles_startfire);
	AddCmdExport(L, "vehicles", "getRandomOfTypeInArea", l_vehicles_getrandomoftypeinarea);
	AddCmdExport(L, "vehicles", "setRam", l_vehicles_setram);
	AddCmdExport(L, "vehicles", "switchSiren", l_vehicles_switchsiren);
	AddCmdExport(L, "vehicles", "setWatertight", l_vehicles_setwatertight);
	AddCmdExport(L, "vehicles", "turnToFaceCoord", l_vehicles_turntofacecoord);
	AddCmdExport(L, "vehicles", "setStatus", l_vehicles_setstatus);
	AddCmdExport(L, "vehicles", "setStrong", l_vehicles_setstrong);
	AddCmdExport(L, "vehicles", "createRandomForPark", l_vehicles_createrandomforpark);
	AddCmdExport(L, "vehicles", "getClosestNodeWithHeading", l_vehicles_getclosestnodewithheading);
	AddCmdExport(L, "vehicles", "getRandomOfTypeInZone", l_vehicles_getrandomoftypeinzone);
	AddCmdExport(L, "vehicles", "setBlock", l_vehicles_setblock);
	AddCmdExport(L, "vehicles", "setFunnySuspension", l_vehicles_setfunnysuspension);
	AddCmdExport(L, "vehicles", "setBigWheels", l_vehicles_setbigwheels);
	AddCmdExport(L, "vehicles", "setVisible", l_vehicles_setvisible);
	AddCmdExport(L, "vehicles", "hasDrugBeenShotDown", l_vehicles_hasdrugbeenshotdown);
	AddCmdExport(L, "vehicles", "hasDropOffBeenShotDown", l_vehicles_hasdropoffbeenshotdown);
	AddCmdExport(L, "vehicles", "findDropOffCoordinates", l_vehicles_finddropoffcoordinates);
	AddCmdExport(L, "vehicles", "findDrugCoordinates", l_vehicles_finddrugcoordinates);
	AddCmdExport(L, "vehicles", "isCraneLifting", l_vehicles_iscranelifting);
	AddCmdExport(L, "vehicles", "changeGarageTypeWithModel", l_vehicles_changegaragetypewithmodel);
	AddCmdExport(L, "vehicles", "isVisiblyDamaged", l_vehicles_isvisiblydamaged);
	AddCmdExport(L, "vehicles", "startCatalina", l_vehicles_startcatalina);
	AddCmdExport(L, "vehicles", "catalinaTakeOff", l_vehicles_catalinatakeoff);
	AddCmdExport(L, "vehicles", "removeCatalina", l_vehicles_removecatalina);
	AddCmdExport(L, "vehicles", "hasCatalinaBeenShotDown", l_vehicles_hascatalinabeenshotdown);
	AddCmdExport(L, "vehicles", "grabCatalina", l_vehicles_grabcatalina);
	AddCmdExport(L, "vehicles", "catalinaFlyAway", l_vehicles_catalinaway);

	AddCmdExport(L, "world", "setZoneGroup", l_world_setzonegroup);
	AddCmdExport(L, "world", "isAreaOccupied", l_world_isareaoccupied);
	AddCmdExport(L, "world", "isSniperBulletInArea", l_world_issniperbulletinarea);
	AddCmdExport(L, "world", "openGarage", l_world_opengarage);
	AddCmdExport(L, "world", "closeGarage", l_world_closegarage);
	AddCmdExport(L, "world", "isGarageOpen", l_world_isgarageopen);
	AddCmdExport(L, "world", "isGarageClosed", l_world_isgarageclosed);
	AddCmdExport(L, "world", "clearArea", l_world_cleararea);
	AddCmdExport(L, "world", "clearAreaOfCars", l_world_clearareaofcars);
	AddCmdExport(L, "world", "setRotatingGarageDoor", l_world_setrotatinggaragedoor);
	AddCmdExport(L, "world", "hasImportGarageSlotBeenFilled", l_world_hasimportgarageslotbeenfilled);
	AddCmdExport(L, "world", "isCollisionInMemory", l_world_iscollisioninmemory);

	AddCmdExport(L, "camera", "setZoom", l_camera_setzoom);
	AddCmdExport(L, "camera", "noSpecialForThisGarage", l_camera_nospecialforthisgarage);

	AddCmdExport(L, "weapons", "createPickupWithAmmo", l_weapons_createpickupwithammo);

	AddCmdExport(L, "script", "hasResprayHappened", l_script_hasresprayhappened);
	AddCmdExport(L, "script", "setFreeResprays", l_script_setfreeresprays);
	AddCmdExport(L, "script", "playMissionPassedTune", l_script_playmissionpassedtune);
	AddCmdExport(L, "script", "removeRoute", l_script_removeroute);
	AddCmdExport(L, "script", "switchRubbish", l_script_switchrubbish);
	AddCmdExport(L, "script", "switchWorldProcessing", l_script_switchworldprocessing);
	AddCmdExport(L, "script", "scriptName", l_script_scriptname);
	AddCmdExport(L, "script", "saveIntToDebugFile", l_script_saveinttodebugfile);
	AddCmdExport(L, "script", "saveFloatToDebugFile", l_script_savefloattodebugfile);
	AddCmdExport(L, "script", "saveNewlineToDebugFile", l_script_savenewlinetodebugfile);
	AddCmdExport(L, "script", "isPointObscuredByAMissionEntity", l_script_ispointobscuredbymissionentity);
	AddCmdExport(L, "script", "isIcecreamJingle", l_script_isicecreamjingle);
	AddCmdExport(L, "script", "displayOnscreenCounterWithString", l_script_displayonscreencounterwithstring);
	AddCmdExport(L, "script", "activateSaveMenu", l_script_activatesavemenu);
	AddCmdExport(L, "script", "startDrugRun", l_script_startdrugrun);
	AddCmdExport(L, "script", "startDrugDropOff", l_script_startdrugdropoff);
	AddCmdExport(L, "script", "hasDrugRunBeenCompleted", l_script_hasdrugrunbeencompleted);
	AddCmdExport(L, "script", "industrialPassed", l_script_industrialpassed);
	AddCmdExport(L, "script", "commercialPassed", l_script_commercialpassed);
	AddCmdExport(L, "script", "suburbanPassed", l_script_suburbanpassed);
	AddCmdExport(L, "script", "startKillFrenzyHeadshot", l_script_startkillfrenzyheadshot);
	AddCmdExport(L, "script", "activateMilitaryCrane", l_script_activatemilitarycrane);
	AddCmdExport(L, "script", "setMotionBlur", l_script_setmotionblur);
	AddCmdExport(L, "script", "switchRoadsOnAngled", l_script_switchroadsonangled);
	AddCmdExport(L, "script", "switchRoadsOffAngled", l_script_switchroadsoffangled);

	AddCmdExport(L, "objects", "rotate", l_objects_rotate);
	AddCmdExport(L, "objects", "slide", l_objects_slide);
	AddCmdExport(L, "objects", "placeRelativeToCar", l_objects_placerelativetocar);
	AddCmdExport(L, "objects", "makeTargettable", l_objects_maketargettable);
	AddCmdExport(L, "objects", "setVisibilityOfClosestOfType", l_objects_setvisibilityofclosestoftype);
	AddCmdExport(L, "objects", "hasBeenDamaged", l_objects_hasbeendamaged);
	AddCmdExport(L, "objects", "setVelocity", l_objects_setvelocity);
	AddCmdExport(L, "objects", "addToVelocity", l_objects_addtovelocity);
	AddCmdExport(L, "objects", "setCollision", l_objects_setcollision);
	AddCmdExport(L, "objects", "setDynamic", l_objects_setdynamic);
	AddCmdExport(L, "objects", "doesExist", l_objects_doesexist);
	AddCmdExport(L, "objects", "flashHud", l_objects_flashhud);

	AddCmdExport(L, "fx", "addMovingParticleEffect", l_fx_addmovingparticleeffect);
	AddCmdExport(L, "fx", "removeParticleEffectsInArea", l_fx_removeparticleeffectsinarea);
	AddCmdExport(L, "fx", "isExplosionInArea", l_fx_isexplosioninarea);
	AddCmdExport(L, "fx", "isExplosionInZone", l_fx_isexplosioninzone);

	AddCmdExport(L, "streaming", "loadAllModelsNow", l_streaming_loadallmodelsnow);
	AddCmdExport(L, "streaming", "loadSprite", l_streaming_loadsprite);
	AddCmdExport(L, "streaming", "switchStreaming", l_streaming_switchstreaming);
	AddCmdExport(L, "streaming", "swapNearestBuilding", l_streaming_swapnearestbuilding);
	AddCmdExport(L, "streaming", "setWantedMultiplier", l_streaming_setwantedmultiplier);
	AddCmdExport(L, "streaming", "startChaseScene", l_streaming_startchasescene);
	AddCmdExport(L, "streaming", "stopChaseScene", l_streaming_stopchasescene);

	AddCmdExport(L, "messages", "printWith2NumbersBig", l_messages_printwith2numbersbig);
	AddCmdExport(L, "messages", "printStringInStringNow", l_messages_printstringinstringnow);
	AddCmdExport(L, "messages", "loadTextureDictionary", l_messages_loadtexturedictionary);
	AddCmdExport(L, "messages", "removeTextureDictionary", l_messages_removetexturedictionary);
	AddCmdExport(L, "messages", "clearThisPrint", l_messages_clearthisprint);
	AddCmdExport(L, "messages", "clearThisBigPrint", l_messages_clearthisbigprint);
	AddCmdExport(L, "messages", "policeRadio", l_messages_policeradio);
	AddCmdExport(L, "messages", "printHelp", l_messages_printhelp);
	AddCmdExport(L, "messages", "clearHelp", l_messages_clearhelp);
	AddCmdExport(L, "messages", "printWith3NumbersBig", l_messages_printwith3numbersbig);
	AddCmdExport(L, "messages", "printWith4NumbersBig", l_messages_printwith4numbersbig);
	AddCmdExport(L, "messages", "printWith5NumbersBig", l_messages_printwith5numbersbig);
	AddCmdExport(L, "messages", "printWith6NumbersBig", l_messages_printwith6numbersbig);
	AddCmdExport(L, "messages", "printStringInString", l_messages_printstringinstring);
	AddCmdExport(L, "messages", "printStringInStringSoon", l_messages_printstringinstringsoon);
	AddCmdExport(L, "messages", "set2RepeatedPhoneMessages", l_messages_set2repeatedphonemessages);
	AddCmdExport(L, "messages", "set2PhoneMessages", l_messages_set2phonemessages);
	AddCmdExport(L, "messages", "set3RepeatedPhoneMessages", l_messages_set3repeatedphonemessages);
	AddCmdExport(L, "messages", "set3PhoneMessages", l_messages_set3phonemessages);
	AddCmdExport(L, "messages", "set4RepeatedPhoneMessages", l_messages_set4repeatedphonemessages);
	AddCmdExport(L, "messages", "set4PhoneMessages", l_messages_set4phonemessages);
	AddCmdExport(L, "messages", "set5RepeatedPhoneMessages", l_messages_set5repeatedphonemessages);
	AddCmdExport(L, "messages", "set5PhoneMessages", l_messages_set5phonemessages);
	AddCmdExport(L, "messages", "set6RepeatedPhoneMessages", l_messages_set6repeatedphonemessages);
	AddCmdExport(L, "messages", "set6PhoneMessages", l_messages_set6phonemessages);
	AddCmdExport(L, "messages", "isPhoneDisplaying", l_messages_isphonedisplaying);

	AddCmdExport(L, "game", "freezeOnscreenTimer", l_game_freezeonscreentimer);
	AddCmdExport(L, "game", "displayOnscreenTimerWithString", l_game_displayonscreentimerwithstring);
	AddCmdExport(L, "game", "hasSaveGameFinished", l_game_hassavegamefinished);
	AddCmdExport(L, "game", "isNastyGame", l_game_isnastygame);

	AddCmdExport(L, "audio", "loadMission", l_audio_loadmission);
	AddCmdExport(L, "audio", "hasMissionLoaded", l_audio_hasmissionloaded);
	AddCmdExport(L, "audio", "playMission", l_audio_playmission);
	AddCmdExport(L, "audio", "hasMissionFinished", l_audio_hasmissionfinished);
	AddCmdExport(L, "audio", "setMissionPosition", l_audio_setmissionposition);

	AddCmdExport(L, "pickups", "getCollectable1sCollected", l_pickups_getcollectable1scollected);

	AddCmdExport(L, "radar", "addForPickup", l_radar_addforpickup);
	AddCmdExport(L, "radar", "addForPickupOld", l_radar_addforpickupold);
	AddCmdExport(L, "radar", "addSpriteForPickup", l_radar_addspriteforpickup);
}
