#include "common.h"
#include "LuaCmdExports.h"

#include "AnimManager.h"
#include "Automobile.h"
#include "Camera.h"
#include "CarCtrl.h"
#include "DMAudio.h"
#include "Gangs.h"
#include "GameLogic.h"
#include "Garages.h"
#include "General.h"
#include "Hud.h"
#include "Pad.h"
#include "Ped.h"
#include "PedAttractor.h"
#include "PedType.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Population.h"
#include "RpAnimBlend.h"
#include "Script.h"
#include "ScriptCommands.h"
#include "ScriptThreads.h"
#include "Stats.h"
#include "Timer.h"
#include "Vehicle.h"
#include "VisibilityPlugins.h"
#include "Wanted.h"
#include "WaterLevel.h"
#include "Weapon.h"
#include "World.h"
#include "Zones.h"
#ifdef MISSION_REPLAY
#include "GenericGameStorage.h"
#endif
#if (defined GTAVC_JP_PATCH || defined SUPPORT_JAPANESE_SCRIPT)
#include "Frontend.h"
#endif

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Opcodes 1400..1499: the command bodies of that block, as methods on their
// modules. Each one is added with AddCmdExport; the opcode switch they were
// cases of is gone.
//
// The bodies are the switch's own code, with the handle a script passes
// resolved through its pool first. A handle that no longer names anything is a
// Lua error, which is the script_assert each body opened with; the `if (p ==
// nil) return 0` that two of them keep after the assert was dead in a debug
// build, so it is not repeated here.
//
// REGISTER_ODDJOB_MISSION_PASSED is the one command of the block whose Lua
// mapping in core/cmd.lua was shorter than the case (it was stats.missionPassed
// alone): the wrapper below calls this body instead, the way the other blocks
// replace a shorthand with the whole command.
//
// Two names differ from the generated ones, because the generated name was
// taken or did not say what the command is:
//
//   DISPLAY_RADAR               radar.setVisible
//     radar.display is one blip's own display flags (ChangeBlipDisplay), so the
//     generated name would have overwritten it with the HUD switch.
//   IS_IN_CAR_FIRE_BUTTON_PRESSED  input.isCarGunFired
//     it asks the pad, not a vehicle: the generated vehicles.isInFireButtonPressed
//     takes no vehicle at all.
//
// Every other command of the block is already Lua: see core/cmd/1400_1499.lua
// and core/cmd.lua. The two cases the engine never had are here now, written
// from the car and character versions they sit between: SET_LOAD_COLLISION_FOR_
// OBJECT_FLAG is the same wait on an object, and GET_RANDOM_ICE_CREAM_CUSTOMER_
// IN_ZONE is the area search with the zone's own test instead of a box.
// SET_ONSCREEN_COUNTER_FLASH_WHEN_FIRST_DISPLAYED is not here: it is the
// branch of the case block this build does not take (it has the Japanese
// patch), it has no opcode name in this build, and it did nothing anyway.

// The character a handle names, or a Lua error. Every body below asserted its
// pointer, and the assert is the error.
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

static CPlayerInfo *
PlayerAt(lua_State *L, int index)
{
	int32 player = (int32)luaL_checkinteger(L, index);
	if(player < 0 || player >= NUMPLAYERS)
		luaL_error(L, "player: %d is not a player slot", player);
	return &CWorld::Players[player];
}

// ThisIsAValidRandomPed, the filter the random-character searches put on a
// ped's type: a plain function of the four flags the command gives it.
static bool
ValidRandomPedType(uint32 pedtype, int civ, int gang, int criminal)
{
	switch(pedtype){
	case PEDTYPE_CIVMALE:
	case PEDTYPE_CIVFEMALE:
		return civ;
	case PEDTYPE_GANG1:
	case PEDTYPE_GANG2:
	case PEDTYPE_GANG3:
	case PEDTYPE_GANG4:
	case PEDTYPE_GANG5:
	case PEDTYPE_GANG6:
	case PEDTYPE_GANG7:
	case PEDTYPE_GANG8:
	case PEDTYPE_GANG9:
		return gang;
	case PEDTYPE_CRIMINAL:
	case PEDTYPE_PROSTITUTE:
		return criminal;
	default:
		return false;
	}
}

// CLEAR_ALL_CHAR_ANIMS: the character forgets every animation he was playing
// and stands idle again. Nothing happens while he is in a car, which owns his
// animation.
static int
l_peds_clearallanims(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	if(ped->bInVehicle)
		return 0;
	ped->m_pVehicleAnim = nil;
	ped->RestartNonPartialAnims();
	RpAnimBlendClumpRemoveAllAssociations(ped->GetClump());
	ped->SetPedState(PED_IDLE);
	ped->SetMoveState(PEDMOVE_STILL);
	ped->m_nLastPedState = PED_NONE;
	ped->ClearAimFlag();
	ped->ClearLookFlag();
	ped->bIsPointingGunAt = false;
	if(ped->IsPlayer())
		((CPlayerPed*)ped)->m_fMoveSpeed = 0.0f;
	else
		ped->m_nStoredMoveState = PEDMOVE_STILL;
	CAnimManager::AddAnimation(ped->GetClump(), ped->m_animGroup, ANIM_STD_IDLE);
	ped->bIsPedDieAnimPlaying = false;
	return 0;
}

// SET_MAXIMUM_NUMBER_OF_CARS_IN_GARAGE: how many the garage keeps, by garage
// number.
static int
l_world_setmaximumnumberofcarsingarage(lua_State *L)
{
	CGarages::SetMaxNumStoredCarsForGarage((int16)luaL_checkinteger(L, 1),
	                                       (uint8)luaL_checkinteger(L, 2));
	return 0;
}

// WANTED_STARS_ARE_FLASHING: the stars flash while the level the player has is
// under the one he reached: he is on his way down.
static int
l_game_wantedstarsareflashing(lua_State *L)
{
	(void)L;
	CWanted *wanted = CWorld::Players[CWorld::PlayerInFocus].m_pPed->m_pWanted;
	lua_pushboolean(L, wanted->m_nMinWantedLevel - wanted->GetWantedLevel() > 0);
	return 1;
}

// SET_ALLOW_HURRICANES: the weather may (or may not) bring a hurricane.
static int
l_script_setallowhurricanes(lua_State *L)
{
	CStats::NoMoreHurricanes = (int32)luaL_checkinteger(L, 1);
	return 0;
}

// PLAY_ANNOUNCEMENT: one of the radio announcements, by its index in the
// streamed announcement list.
static int
l_script_playannouncement(lua_State *L)
{
	int32 announcement = (int32)luaL_checkinteger(L, 1);
	DMAudio.PlayRadioAnnouncement(announcement + STREAMED_SOUND_ANNOUNCE_BRIDGE_CLOSED);
	return 0;
}

// SET_PLAYER_IS_IN_STADIUM: whether the player is inside the stadium, which the
// script says instead of the game working it out.
static int
l_player_setisinstadium(lua_State *L)
{
	CTheScripts::bPlayerIsInTheStatium = luaL_checkinteger(L, 1) != 0;
	return 0;
}

// GET_BUS_FARES_COLLECTED_BY_PLAYER: the fares the player took as a bus driver
// since the last time this was asked, and the count starts over.
static int
l_player_getbusfarescollected(lua_State *L)
{
	CPlayerInfo *info = PlayerAt(L, 1);
	int32 fares = info->m_pPed->m_nLastBusFareCollected;
	info->m_pPed->m_nLastBusFareCollected = 0;
	lua_pushinteger(L, fares);
	return 1;
}

// SET_CHAR_OBJ_BUY_ICE_CREAM: send the character to the van's window, if the
// van has an attractor he can reach and a place for him. The answer is whether
// he was registered with it.
static int
l_peds_setobjbuyicecream(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CVehicle *vehicle = VehicleAt(L, 2);
	int32 registered = 0;
	if(ped->m_objective == OBJECTIVE_NONE && !ped->bHasAlreadyUsedAttractor){
		C2dEffect *effect = (C2dEffect*)GetPedAttractorManager()->GetEffectForIceCreamVan(vehicle, ped->GetPosition()); // has to be casted, because inner methods are const
		if(effect){
			CVector pos;
			CPedAttractorManager::ComputeEffectPos(effect, vehicle->GetMatrix(), pos);
			if((ped->GetPosition() - pos).MagnitudeSqr() < SQR(20.0f)){
				if(GetPedAttractorManager()->HasEmptySlot(effect) && GetPedAttractorManager()->IsApproachable(effect, vehicle->GetMatrix(), 0, ped)){
					if(GetPedAttractorManager()->RegisterPedWithAttractor(ped, effect, vehicle->GetMatrix()))
						registered = 1;
				}
			}
		}
	}
	lua_pushinteger(L, registered);
	return 1;
}

// DISPLAY_RADAR: the radar is drawn unless the command turns it off.
static int
l_radar_setvisible(lua_State *L)
{
	CHud::m_HideRadar = luaL_checkinteger(L, 1) == 0;
	return 0;
}

// IS_PLAYER_IN_INFO_ZONE: whether the player is in the information zone named
// by the key. The key is the eight characters the byte code held; the zone's
// name is the same eight.
static int
l_player_isininfozone(lua_State *L)
{
	CPlayerInfo *info = PlayerAt(L, 1);
	const char *text = luaL_checkstring(L, 2);
	char key[KEY_LENGTH_IN_SCRIPT];
	memset(key, 0, KEY_LENGTH_IN_SCRIPT);
	strncpy(key, text, KEY_LENGTH_IN_SCRIPT);
	key[KEY_LENGTH_IN_SCRIPT - 1] = '\0';
	CVector pos = info->GetPos();
	CZone *infoZone = CTheZones::FindInformationZoneForPosition(&pos);
	lua_pushboolean(L, strncmp(key, infoZone->name, 8) == 0); // original code doesn't seem to be using strncmp in here and compare 2 ints instead
	return 1;
}

// CLEAR_CHAR_ICE_CREAM_PURCHASE: take the character back out of the van's
// attractor, which leaves the queue.
static int
l_peds_clearicecreampurchase(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	if(ped->m_attractor)
		GetPedAttractorManager()->DeRegisterPed(ped, ped->m_attractor);
	return 0;
}

// IS_IN_CAR_FIRE_BUTTON_PRESSED: the pad's own fire control, which in a car is
// the drive-by trigger.
static int
l_input_iscargunfired(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, CPad::GetPad(0)->GetCarGunFired());
	return 1;
}

// HAS_CHAR_ATTEMPTED_ATTRACTOR: whether the character was ever registered with
// an attractor, which is what stops him being sent to another.
static int
l_peds_hasattemptedattractor(lua_State *L)
{
	lua_pushboolean(L, PedAt(L, 1)->bHasAlreadyUsedAttractor);
	return 1;
}

// SET_LOAD_COLLISION_FOR_CAR_FLAG: the car waits for its collision (the script
// is about to place it) or stops waiting. In a mission the wait also takes the
// car out of the world and puts it back, so it is not processed meanwhile.
static int
l_vehicles_setloadcollisionforflag(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	if(luaL_checkinteger(L, 2)){
		vehicle->bDontLoadCollision = false;
		if(CScriptThreads::CurrentIsMission()){
			CWorld::Remove(vehicle);
			vehicle->bIsStaticWaitingForCollision = true;
			CWorld::Add(vehicle);
		}
	}
	else {
		vehicle->bDontLoadCollision = true;
		if(vehicle->bIsStaticWaitingForCollision){
			vehicle->bIsStaticWaitingForCollision = false;
			if(!vehicle->GetIsStatic())
				vehicle->AddToMovingList();
		}
	}
	return 0;
}

// SET_LOAD_COLLISION_FOR_CHAR_FLAG: the same for a character.
static int
l_peds_setloadcollisionforflag(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	if(luaL_checkinteger(L, 2)){
		ped->bDontLoadCollision = false;
		if(CScriptThreads::CurrentIsMission()){
			CWorld::Remove(ped);
			ped->bIsStaticWaitingForCollision = true;
			CWorld::Add(ped);
		}
	}
	else {
		ped->bDontLoadCollision = true;
		if(ped->bIsStaticWaitingForCollision){
			ped->bIsStaticWaitingForCollision = false;
			if(!ped->GetIsStatic())
				ped->AddToMovingList();
		}
	}
	return 0;
}

// SET_LOAD_COLLISION_FOR_OBJECT_FLAG: the object version of the two above, the
// same wait for collision, but on a map object instead of a car or a character.
static int
l_objects_setloadcollisionforflag(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	if(luaL_checkinteger(L, 2)){
		object->bDontLoadCollision = false;
		if(CScriptThreads::CurrentIsMission()){
			CWorld::Remove(object);
			object->bIsStaticWaitingForCollision = true;
			CWorld::Add(object);
		}
	}
	else {
		object->bDontLoadCollision = true;
		if(object->bIsStaticWaitingForCollision){
			object->bIsStaticWaitingForCollision = false;
			if(!object->GetIsStatic())
				object->AddToMovingList();
		}
	}
	return 0;
}

// ADD_BIG_GUN_FLASH: the muzzle flash of a big gun, from a start to an end
// point in the world.
static int
l_script_addbiggunflash(lua_State *L)
{
	CVector start((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
	              (float)luaL_checknumber(L, 3));
	CVector end((float)luaL_checknumber(L, 4), (float)luaL_checknumber(L, 5),
	            (float)luaL_checknumber(L, 6));
	CWeapon::AddGunFlashBigGuns(start, end);
	return 0;
}

// HAS_CHAR_BOUGHT_ICE_CREAM: whether the character bought one from the van
// since the last time this was asked (CLEAR_CHAR_ICE_CREAM_PURCHASE is the
// other half of the pair, but the flag is the ped's own).
static int
l_peds_hasboughticecream(lua_State *L)
{
	lua_pushboolean(L, PedAt(L, 1)->bBoughtIceCream);
	return 1;
}

// SET_SHORTCUT_PICKUP_POINT: where the player starts again after a death, with
// the heading he faces there.
static int
l_pickups_setshortcutpoint(lua_State *L)
{
	CGameLogic::AddShortCutPointAfterDeath(CVector((float)luaL_checknumber(L, 1),
	                                              (float)luaL_checknumber(L, 2),
	                                              (float)luaL_checknumber(L, 3)),
	                                       (float)luaL_checknumber(L, 4));
	return 0;
}

// SET_SHORTCUT_DROPOFF_POINT_FOR_MISSION: where the mission's shortcut ride
// leaves the player, with the heading he faces there.
static int
l_script_setshortcutdropoffpointformission(lua_State *L)
{
	CGameLogic::AddShortCutDropOffPointForMission(CVector((float)luaL_checknumber(L, 1),
	                                                     (float)luaL_checknumber(L, 2),
	                                                     (float)luaL_checknumber(L, 3)),
	                                              (float)luaL_checknumber(L, 4));
	return 0;
}

// GET_RANDOM_ICE_CREAM_CUSTOMER_IN_AREA: a random character of the population
// inside the area who may be sent to the van. He becomes a mission character,
// so the mission that asked owns him, and the answer is his handle or -1.
static int
l_world_getrandomicecreamcustomerinarea(lua_State *L)
{
	int32 pedHandle = -1;
	CVector pos = FindPlayerCoors();
	float x1 = (float)luaL_checknumber(L, 1);
	float y1 = (float)luaL_checknumber(L, 2);
	float x2 = (float)luaL_checknumber(L, 3);
	float y2 = (float)luaL_checknumber(L, 4);
	int32 civ = (int32)luaL_checkinteger(L, 5);
	int32 gang = (int32)luaL_checkinteger(L, 6);
	int32 criminal = (int32)luaL_checkinteger(L, 7);
	int32 i = CPools::GetPedPool()->GetSize();
	while(--i && pedHandle == -1){
		CPed *ped = CPools::GetPedPool()->GetSlot(i);
		if(!ped)
			continue;
		if(CTheScripts::LastRandomPedId == CPools::GetPedPool()->GetIndex(ped))
			continue;
		if(ped->CharCreatedBy != RANDOM_CHAR)
			continue;
		if(!ped->IsPedInControl())
			continue;
		if(ped->bRemoveFromWorld)
			continue;
		if(ped->bFadeOut)
			continue;
		if(ped->m_nWaitState != WAITSTATE_FALSE)
			continue;
		if(ped->bHasAlreadyUsedAttractor)
			continue;
		if(ped->m_attractor)
			continue;
		if(!ValidRandomPedType(ped->m_nPedType, civ, gang, criminal))
			continue;
		if(ped->bIsLeader || ped->m_leader)
			continue;
		if(!ped->IsWithinArea(x1, y1, x2, y2))
			continue;
		if(pos.z - PED_FIND_Z_OFFSET > ped->GetPosition().z)
			continue;
		if(pos.z + PED_FIND_Z_OFFSET < ped->GetPosition().z)
			continue;
		pedHandle = CPools::GetPedPool()->GetIndex(ped);
		CTheScripts::LastRandomPedId = pedHandle;
		ped->CharCreatedBy = MISSION_CHAR;
		ped->bRespondsToThreats = false;
		++CPopulation::ms_nTotalMissionPeds;
		if(CScriptThreads::CurrentIsMission())
			CTheScripts::MissionCleanUp.AddEntityToList(pedHandle, CLEANUP_CHAR);
	}
	lua_pushinteger(L, pedHandle);
	return 1;
}

// GET_RANDOM_ICE_CREAM_CUSTOMER_IN_ZONE: the customer search above, but the
// character has to stand in the zone the key names instead of inside a box. The
// zone is found the way every other keyed zone command finds one, and the
// checks after it are the area version's own.
static int
l_world_getrandomicecreamcustomerinzone(lua_State *L)
{
	char key[KEY_LENGTH_IN_SCRIPT];
	memset(key, 0, KEY_LENGTH_IN_SCRIPT);
	strncpy(key, luaL_checkstring(L, 1), KEY_LENGTH_IN_SCRIPT);
	key[KEY_LENGTH_IN_SCRIPT - 1] = '\0';
	// A key that names no zone has no customer in it, the same answer the
	// search gives for a zone that has nobody: the navigation zone array is
	// read by index, and -1 is not one.
	int16 zoneId = CTheZones::FindZoneByLabelAndReturnIndex(key, ZONE_DEFAULT);
	if(zoneId < 0){
		lua_pushinteger(L, -1);
		return 1;
	}
	int32 pedHandle = -1;
	CVector pos = FindPlayerCoors();
	CZone *zone = CTheZones::GetNavigationZone((uint16)zoneId);
	int32 civ = (int32)luaL_checkinteger(L, 2);
	int32 gang = (int32)luaL_checkinteger(L, 3);
	int32 criminal = (int32)luaL_checkinteger(L, 4);
	int32 i = CPools::GetPedPool()->GetSize();
	while(--i && pedHandle == -1){
		CPed *ped = CPools::GetPedPool()->GetSlot(i);
		if(!ped)
			continue;
		if(CTheScripts::LastRandomPedId == CPools::GetPedPool()->GetIndex(ped))
			continue;
		if(ped->CharCreatedBy != RANDOM_CHAR)
			continue;
		if(!ped->IsPedInControl())
			continue;
		if(ped->bRemoveFromWorld)
			continue;
		if(ped->bFadeOut)
			continue;
		if(ped->m_nWaitState != WAITSTATE_FALSE)
			continue;
		if(ped->bHasAlreadyUsedAttractor)
			continue;
		if(ped->m_attractor)
			continue;
		if(!ValidRandomPedType(ped->m_nPedType, civ, gang, criminal))
			continue;
		if(ped->bIsLeader || ped->m_leader)
			continue;
		if(!CTheZones::PointLiesWithinZone(&ped->GetPosition(), zone))
			continue;
		if(pos.z - PED_FIND_Z_OFFSET > ped->GetPosition().z)
			continue;
		if(pos.z + PED_FIND_Z_OFFSET < ped->GetPosition().z)
			continue;
		pedHandle = CPools::GetPedPool()->GetIndex(ped);
		CTheScripts::LastRandomPedId = pedHandle;
		ped->CharCreatedBy = MISSION_CHAR;
		ped->bRespondsToThreats = false;
		++CPopulation::ms_nTotalMissionPeds;
		if(CScriptThreads::CurrentIsMission())
			CTheScripts::MissionCleanUp.AddEntityToList(pedHandle, CLEANUP_CHAR);
	}
	lua_pushinteger(L, pedHandle);
	return 1;
}

// UNLOCK_ALL_CAR_DOORS_IN_AREA: every vehicle in the area has its doors
// unlocked, whether or not the script ever made it.
static int
l_vehicles_unlockalldoorsinarea(lua_State *L)
{
	uint32 i = CPools::GetVehiclePool()->GetSize();
	float infX = (float)luaL_checknumber(L, 1);
	float infY = (float)luaL_checknumber(L, 2);
	float supX = (float)luaL_checknumber(L, 3);
	float supY = (float)luaL_checknumber(L, 4);
	while(i--){
		CVehicle *vehicle = CPools::GetVehiclePool()->GetSlot(i);
		if(!vehicle)
			continue;
		if(vehicle->IsWithinArea(infX, infY, supX, supY))
			vehicle->m_nDoorLock = CARLOCK_UNLOCKED;
	}
	return 0;
}

// SET_GANG_ATTACK_PLAYER_WITH_COPS: whether the gang's members go for the
// player when the police are after him too.
static int
l_player_setgangattackwithcops(lua_State *L)
{
	CGangs::SetWillAttackPlayerWithCops((ePedType)((int)PEDTYPE_GANG1 + (int)luaL_checkinteger(L, 1)),
	                                    luaL_checkinteger(L, 2) != 0);
	return 0;
}

// SET_CHAR_FRIGHTENED_IN_JACKED_CAR: the character is held hostage in the car
// he is in, which is what the jacking cutscene reads.
static int
l_peds_setfrightenedinjackedcar(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bHeldHostageInCar = (int32)luaL_checkinteger(L, 2);
	return 0;
}

// SET_VEHICLE_TO_FADE_IN: the vehicle's clump gets that alpha, so it fades in
// as the value climbs.
static int
l_vehicles_settofade(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	CVisibilityPlugins::SetClumpAlpha(vehicle->GetClump(), (int32)luaL_checkinteger(L, 2));
	return 0;
}

// REGISTER_ODDJOB_MISSION_PASSED: the same checkpoint a passed mission does,
// without a name to put in the record.
static int
l_script_registeroddjobmissionpassed(lua_State *L)
{
	(void)L;
	++CStats::MissionsPassed;
	CStats::CheckPointReachedSuccessfully();
	CTheScripts::LastMissionPassedTime = CTimer::GetTimeInMilliseconds();
	CGameLogic::RemoveShortCutDropOffPointForMission();
	return 0;
}

// IS_PLAYER_IN_SHORTCUT_TAXI: whether the player is in the taxi the game put
// him in after a death.
static int
l_player_isinshortcuttaxi(lua_State *L)
{
	CPlayerPed *ped = PlayerAt(L, 1)->m_pPed;
	if(ped == nil)
		return luaL_error(L, "player: %d has no ped", (int32)luaL_checkinteger(L, 1));
	lua_pushboolean(L, ped->bInVehicle && ped->m_pMyVehicle && ped->m_pMyVehicle == CGameLogic::pShortCutTaxi);
	return 1;
}

// IS_CHAR_DUCKING: whether he is in the duck-down animation, which is the only
// thing that says he is crouched.
static int
l_peds_isducking(lua_State *L)
{
	lua_pushboolean(L, RpAnimBlendClumpGetAssociation(PedAt(L, 1)->GetClump(), ANIM_STD_DUCK_DOWN) != nil);
	return 1;
}

// CREATE_DUST_EFFECT_FOR_CUTSCENE_HELI: the dust a helicopter's rotor throws,
// at the ground (or the water) under it. The intensity is capped at 8.
static int
l_vehicles_createdusteffectforcutscene(lua_State *L)
{
	CObject *heli = ObjectAt(L, 1);
	bool found = false;
	float waterLevel = -1000.0f;
	CVector pos = heli->GetPosition();
	float radius = (float)luaL_checknumber(L, 2);
	float ground = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z, &found);
	if(!CWaterLevel::GetWaterLevel(pos.x, pos.y, pos.z, &waterLevel, false))
		waterLevel = 0.0f;
	if(waterLevel > ground)
		ground = waterLevel;
	int32 intensity = (int32)luaL_checkinteger(L, 3);
	if(intensity > 8)
		intensity = 8;
	CVehicle::HeliDustGenerate(heli, (pos.z - ground - 1.0f - radius) * 0.3 + radius, ground, intensity);
	return 0;
}

// DISARM_CAR_BOMB: the bomb is taken off the car, and the character who set it
// is no longer the one who owns it.
static int
l_vehicles_disarmbomb(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	if(vehicle->m_bombType != CARBOMB_NONE){
		vehicle->m_bombType = CARBOMB_NONE;
		vehicle->m_pBombRigger = nil;
	}
	return 0;
}

// IS_JAPANESE_GAME: whether the game was started in Japanese, which the script
// asks before it shows a key or a voice. CGame::japaneseGame follows the
// language the front end applied, so a switch at runtime answers here too.
#if (defined GTAVC_JP_PATCH || defined SUPPORT_JAPANESE_SCRIPT)
static int
l_game_isjapanesegame(lua_State *L)
{
#ifdef MORE_LANGUAGES
	lua_pushboolean(L, CGame::japaneseGame);
#elif (defined GTAVC_JP_PATCH)
	lua_pushboolean(L, true);
#else
	lua_pushboolean(L, false);
#endif
	return 1;
}
#endif

#if (defined GTA_PC && !defined GTAVC_JP_PATCH || defined GTA_XBOX || defined SUPPORT_XBOX_SCRIPT || defined GTA_MOBILE || defined SUPPORT_MOBILE_SCRIPT)
// SHUFFLE_CARD_DECKS: the deck the dealer deals from, built as the game's own
// random order of the cards of that many decks, each round taking one card from
// a shrinking list.
static int
l_script_shufflecarddecks(lua_State *L)
{
	int32 decks = (int32)luaL_checkinteger(L, 1);
	if(decks < 0 || decks > MAX_DECKS)
		return luaL_error(L, "script.shuffleCardDecks: %d decks", decks);
	for(int i = 0; i < CARDS_IN_STACK; i++)
		CTheScripts::CardStack[i] = 0;
	int16 seq[CARDS_IN_STACK];
	for(int i = 0; i < MAX_DECKS * CARDS_IN_DECK; i++)
		seq[i] = i;
	int cardsLeft = CARDS_IN_DECK * decks;
	for(int k = 1; k < CARDS_IN_DECK + 1; k++){
		for(int deck = 0; deck < decks; deck++){
			int index = CGeneral::GetRandomNumberInRange(0, cardsLeft);
			CTheScripts::CardStack[seq[index]] = k;
			for(int l = index; l < cardsLeft; l++){
				if(l + 1 < CARDS_IN_STACK)
					seq[l] = seq[l + 1];
				else
					seq[l] = 0;
			}
			--cardsLeft;
		}
	}
	CTheScripts::CardStackPosition = 0;
	return 0;
}

// FETCH_NEXT_CARD: the next card of the shuffled stack, and the answer is the
// round it belongs to. The position starts over at the end, and at a card that
// was never dealt.
static int
l_script_fetchnextcard(lua_State *L)
{
	(void)L;
	if(CTheScripts::CardStack[CTheScripts::CardStackPosition] == 0)
		CTheScripts::CardStackPosition = 0;
	int32 card = CTheScripts::CardStack[CTheScripts::CardStackPosition++];
	if(CTheScripts::CardStackPosition == CARDS_IN_DECK * MAX_DECKS)
		CTheScripts::CardStackPosition = 0;
	lua_pushinteger(L, card);
	return 1;
}

// GET_OBJECT_VELOCITY: the speed the object is moving at, in meters per second.
static int
l_objects_getvelocity(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVector velocity = GAME_SPEED_TO_METERS_PER_SECOND * object->GetMoveSpeed();
	lua_pushnumber(L, velocity.x);
	lua_pushnumber(L, velocity.y);
	lua_pushnumber(L, velocity.z);
	return 3;
}

// IS_DEBUG_CAMERA_ON: whether the world viewer (the debug camera) is in use.
static int
l_camera_isdebug(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, TheCamera.WorldViewerBeingUsed);
	return 1;
}

// ADD_TO_OBJECT_ROTATION_VELOCITY: turn the object a little faster, and a
// static one starts moving when it is turned.
static int
l_objects_addtorotationvelocity(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVector addition((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
	                 (float)luaL_checknumber(L, 4));
	CVector newSpeed = object->GetTurnSpeed() + addition / GAME_SPEED_TO_METERS_PER_SECOND;
	if(object->bIsStatic){
		object->SetIsStatic(false);
		object->AddToMovingList();
	}
	object->SetTurnSpeed(newSpeed.x, newSpeed.y, newSpeed.z);
	return 0;
}

// SET_OBJECT_ROTATION_VELOCITY: the turn speed the object is given, and a
// static one starts moving when it is turned.
static int
l_objects_setrotationvelocity(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVector addition((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
	                 (float)luaL_checknumber(L, 4));
	CVector newSpeed = addition / GAME_SPEED_TO_METERS_PER_SECOND;
	if(object->bIsStatic){
		object->SetIsStatic(false);
		object->AddToMovingList();
	}
	object->SetTurnSpeed(newSpeed.x, newSpeed.y, newSpeed.z);
	return 0;
}

// IS_OBJECT_STATIC: whether the object is still part of the map, which is what
// stops it being moved by the world.
static int
l_objects_isstatic(lua_State *L)
{
	lua_pushboolean(L, ObjectAt(L, 1)->GetIsStatic());
	return 1;
}

// GET_ANGLE_BETWEEN_2D_VECTORS: the angle between two flat vectors, in radians
// (degrees with the bug fixes), from the dot product over the two lengths.
static int
l_game_getanglebetween2dvectors(lua_State *L)
{
	CVector2D v1((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2));
	CVector2D v2((float)luaL_checknumber(L, 3), (float)luaL_checknumber(L, 4));
	float c = DotProduct2D(v1, v2) / (v1.Magnitude() * v2.Magnitude());
#ifdef FIX_BUGS // command is a SA leftover where it was fixed to this
	lua_pushnumber(L, RADTODEG(Acos(c)));
#else
	lua_pushnumber(L, Acos(c));
#endif
	return 1;
}

// GET_OBJECT_ROTATION_VELOCITY: the speed the object is turning at.
static int
l_objects_getrotationvelocity(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVector speed = object->GetTurnSpeed() * GAME_SPEED_TO_METERS_PER_SECOND;
	lua_pushnumber(L, speed.x);
	lua_pushnumber(L, speed.y);
	lua_pushnumber(L, speed.z);
	return 3;
}

// ADD_VELOCITY_RELATIVE_TO_OBJECT_VELOCITY: push the object along its own
// axes, the addition given in meters per second and scaled by this frame.
static int
l_objects_addvelocityrelativetovelocity(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVector addition((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
	                 (float)luaL_checknumber(L, 4));
	CVector vecAddition = addition * CTimer::GetTimeStep() / GAME_SPEED_TO_METERS_PER_SECOND;
	if(!object->bIsStatic){
		CVector vecCurrSpeed = object->GetSpeed();
		vecCurrSpeed.Normalise();
		if(vecCurrSpeed.z != 1.0){ // NB: not float!
			CVector vx = CrossProduct(vecCurrSpeed, CVector(0.0f, 0.0f, 1.0f));
			vx.Normalise();
			CVector vz = CrossProduct(vx, vecCurrSpeed);
			vz.Normalise();
			// the third term was vecCurrSpeed again, so an addition along
			// the object's third axis never reached it
			CVector vecNewSpeed = object->GetSpeed() + vecAddition.x * vx + vecAddition.y * vecCurrSpeed + vecAddition.z * vz;
			if(object->bIsStatic){
				object->SetIsStatic(false);
				object->AddToMovingList();
			}
			object->SetMoveSpeed(vecNewSpeed);
		}
	}
	return 0;
}

// GET_OBJECT_SPEED: how fast the object moves, in meters per second, whichever
// way it is going.
static int
l_objects_getspeed(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	lua_pushnumber(L, object->GetMoveSpeed().Magnitude() * GAME_SPEED_TO_METERS_PER_SECOND);
	return 1;
}
#endif

#if (defined GTA_MOBILE || defined SUPPORT_MOBILE_SCRIPT)
// IS_MISSION_SKIP: the level of the mission skip, when a mission offers one.
static int
l_script_ismissionskip(lua_State *L)
{
	(void)L;
#ifdef MISSION_REPLAY
	lua_pushinteger(L, MissionSkipLevel);
#else
	lua_pushinteger(L, 0);
#endif
	return 1;
}

// SET_IN_AMMUNATION: telling the game the player is inside an Ammu-Nation.
static int
l_script_setinammunation(lua_State *L)
{
	int32 on = (int32)luaL_checkinteger(L, 1);
#ifdef MISSION_REPLAY
	IsInAmmunation = on;
#else
	(void)on;
#endif
	return 0;
}

// DO_SAVE_GAME: the save the mission asks for, of the given kind.
static int
l_game_dosavegame(lua_State *L)
{
	int32 type = (int32)luaL_checkinteger(L, 1);
#ifdef USE_MISSION_REPLAY_OVERRIDE_FOR_NON_MOBILE_SCRIPT
	UsingMobileScript = true;
#endif
#ifdef MISSION_REPLAY
	SaveGameForPause(type);
#else
	(void)type;
#endif
	return 0;
}

// IS_RETRY: whether the game is offering to start the mission again. The
// mission called porno4 is the one that answers with its own flag.
static int
l_script_isretry(lua_State *L)
{
	(void)L;
	int32 retry = 0;
#ifdef MISSION_REPLAY
	if(strcmp(CScriptThreads::Current(), "porno4") != 0)
		retry = AllowMissionReplay;
#ifdef FIX_BUGS
	else
		retry = gbTryingPorn4Again;
#else
	else if(gbTryingPorn4Again)
		retry = 1;
#endif
#endif
	lua_pushinteger(L, retry);
	return 1;
}
#endif

#if (defined GTA_XBOX || defined SUPPORT_XBOX_SCRIPT || defined GTA_MOBILE || defined SUPPORT_MOBILE_SCRIPT)
// MARK_CUTSCENE_START, MARK_CUTSCENE_END and CUTSCENE_SCROLL: the three cases
// the mobile and Xbox builds add to this block, under the comment that says it
// is unknown what they do. Each of them is a bare return, so the three share the
// one body that says so.
static int
l_cutscene_nothing(lua_State *L)
{
	(void)L;
	return 0;
}
#endif

// The commands below were Lua before the switch was emptied (core/cmd.lua and
// core/cmd/1400_1499.lua own the cmd.NAME that runs, so it never comes here).
// The generated wrapper still names a module method for each of them, and a
// script may call one directly; it went through the case until the case was
// deleted, so the body is here as well and the module keeps answering.

// REGISTER_VIGILANTE_LEVEL: the best vigilante level reached.
static int
l_script_registervigilantelevel(lua_State *L)
{
	CStats::RegisterLevelVigilanteMission((int32)luaL_checkinteger(L, 1));
	return 0;
}

// REGISTER_BEST_POSITION: the best position in a race, by event and place.
static int
l_script_registerbestposition(lua_State *L)
{
	CStats::RegisterBestPosition((int32)luaL_checkinteger(L, 1),
	                             (int32)luaL_checkinteger(L, 2));
	return 0;
}

// GET_PROGRESS_PERCENTAGE: how much of the game is finished, as a percentage.
static int
l_script_getprogresspercentage(lua_State *L)
{
	(void)L;
	lua_pushnumber(L, CStats::GetPercentageProgress());
	return 1;
}

// REGISTER_FIRE_LEVEL: the best fire mission level reached.
static int
l_fx_registerfirelevel(lua_State *L)
{
	CStats::RegisterLevelFireMission((int32)luaL_checkinteger(L, 1));
	return 0;
}

// IS_AUSTRALIAN_GAME: this is not the Australian release. The case had no check
// in it either, only a comment asking whether there should be one.
static int
l_game_isaustraliangame(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, false);
	return 1;
}

// DO_2D_RECTANGLES_COLLIDE: two rectangles, each a centre with a width and a
// height, and whether they overlap on both axes.
static int
l_script_do2drectanglescollide(lua_State *L)
{
	float x1 = (float)luaL_checknumber(L, 1);
	float y1 = (float)luaL_checknumber(L, 2);
	float w1 = (float)luaL_checknumber(L, 3);
	float h1 = (float)luaL_checknumber(L, 4);
	float x2 = (float)luaL_checknumber(L, 5);
	float y2 = (float)luaL_checknumber(L, 6);
	float w2 = (float)luaL_checknumber(L, 7);
	float h2 = (float)luaL_checknumber(L, 8);
	float infX1 = x1 - w1 * 0.5; // NB: not float
	float supX1 = x1 + w1 * 0.5;
	float infX2 = x2 - w2 * 0.5;
	float supX2 = x2 + w2 * 0.5;
	float infY1 = y1 - h1 * 0.5;
	float supY1 = y1 + h1 * 0.5;
	float infY2 = y2 - h2 * 0.5;
	float supY2 = y2 + h2 * 0.5;
	bool collide = true;
	if(infY2 > supY1)
		collide = false;
	if(infY1 > supY2)
		collide = false;
	if(infX2 > supX1)
		collide = false;
	if(infX1 > supX2)
		collide = false;
	lua_pushboolean(L, collide);
	return 1;
}

// DUMMY: the mobile build's "unknown command", which takes nothing and does
// nothing.
static int
l_objects_dummy(lua_State *L)
{
	(void)L;
	return 0;
}

void
OpenCmdExports6(lua_State *L)
{
	AddCmdExport(L, "peds", "clearAllAnims", l_peds_clearallanims);
	AddCmdExport(L, "world", "setMaximumNumberOfCarsInGarage", l_world_setmaximumnumberofcarsingarage);
	AddCmdExport(L, "game", "wantedStarsAreFlashing", l_game_wantedstarsareflashing);
	AddCmdExport(L, "script", "setAllowHurricanes", l_script_setallowhurricanes);
	AddCmdExport(L, "script", "playAnnouncement", l_script_playannouncement);
	AddCmdExport(L, "player", "setIsInStadium", l_player_setisinstadium);
	AddCmdExport(L, "player", "getBusFaresCollected", l_player_getbusfarescollected);
	AddCmdExport(L, "peds", "setObjBuyIceCream", l_peds_setobjbuyicecream);
	AddCmdExport(L, "radar", "setVisible", l_radar_setvisible);
	AddCmdExport(L, "player", "isInInfoZone", l_player_isininfozone);
	AddCmdExport(L, "peds", "clearIceCreamPurchase", l_peds_clearicecreampurchase);
	AddCmdExport(L, "input", "isCarGunFired", l_input_iscargunfired);
	// the generated wrapper's name for the same command, kept answering as it
	// did through the case
	AddCmdExport(L, "vehicles", "isInFireButtonPressed", l_input_iscargunfired);
	AddCmdExport(L, "peds", "hasAttemptedAttractor", l_peds_hasattemptedattractor);
	AddCmdExport(L, "vehicles", "setLoadCollisionForFlag", l_vehicles_setloadcollisionforflag);
	AddCmdExport(L, "peds", "setLoadCollisionForFlag", l_peds_setloadcollisionforflag);
	AddCmdExport(L, "objects", "setLoadCollisionForFlag", l_objects_setloadcollisionforflag);
	AddCmdExport(L, "script", "addBigGunFlash", l_script_addbiggunflash);
	AddCmdExport(L, "peds", "hasBoughtIceCream", l_peds_hasboughticecream);
	AddCmdExport(L, "pickups", "setShortcutPoint", l_pickups_setshortcutpoint);
	AddCmdExport(L, "script", "setShortcutDropoffPointForMission", l_script_setshortcutdropoffpointformission);
	AddCmdExport(L, "world", "getRandomIceCreamCustomerInArea", l_world_getrandomicecreamcustomerinarea);
	AddCmdExport(L, "world", "getRandomIceCreamCustomerInZone", l_world_getrandomicecreamcustomerinzone);
	AddCmdExport(L, "vehicles", "unlockAllDoorsInArea", l_vehicles_unlockalldoorsinarea);
	AddCmdExport(L, "player", "setGangAttackWithCops", l_player_setgangattackwithcops);
	AddCmdExport(L, "peds", "setFrightenedInJackedCar", l_peds_setfrightenedinjackedcar);
	AddCmdExport(L, "vehicles", "setToFade", l_vehicles_settofade);
	AddCmdExport(L, "script", "registerOddjobMissionPassed", l_script_registeroddjobmissionpassed);
	AddCmdExport(L, "player", "isInShortcutTaxi", l_player_isinshortcuttaxi);
	AddCmdExport(L, "peds", "isDucking", l_peds_isducking);
	AddCmdExport(L, "vehicles", "createDustEffectForCutscene", l_vehicles_createdusteffectforcutscene);
	AddCmdExport(L, "vehicles", "disarmBomb", l_vehicles_disarmbomb);
#if (defined GTAVC_JP_PATCH || defined SUPPORT_JAPANESE_SCRIPT)
	AddCmdExport(L, "game", "isJapaneseGame", l_game_isjapanesegame);
#endif
#if (defined GTA_PC && !defined GTAVC_JP_PATCH || defined GTA_XBOX || defined SUPPORT_XBOX_SCRIPT || defined GTA_MOBILE || defined SUPPORT_MOBILE_SCRIPT)
	AddCmdExport(L, "script", "shuffleCardDecks", l_script_shufflecarddecks);
	AddCmdExport(L, "script", "fetchNextCard", l_script_fetchnextcard);
	AddCmdExport(L, "objects", "getVelocity", l_objects_getvelocity);
	AddCmdExport(L, "camera", "isDebug", l_camera_isdebug);
	AddCmdExport(L, "objects", "addToRotationVelocity", l_objects_addtorotationvelocity);
	AddCmdExport(L, "objects", "setRotationVelocity", l_objects_setrotationvelocity);
	AddCmdExport(L, "objects", "isStatic", l_objects_isstatic);
	AddCmdExport(L, "game", "getAngleBetween2dVectors", l_game_getanglebetween2dvectors);
	AddCmdExport(L, "objects", "getRotationVelocity", l_objects_getrotationvelocity);
	AddCmdExport(L, "objects", "addVelocityRelativeToVelocity", l_objects_addvelocityrelativetovelocity);
	AddCmdExport(L, "objects", "getSpeed", l_objects_getspeed);
#endif
#if (defined GTA_MOBILE || defined SUPPORT_MOBILE_SCRIPT)
	AddCmdExport(L, "script", "isMissionSkip", l_script_ismissionskip);
	AddCmdExport(L, "script", "setInAmmunation", l_script_setinammunation);
	AddCmdExport(L, "game", "doSaveGame", l_game_dosavegame);
	AddCmdExport(L, "script", "isRetry", l_script_isretry);
	AddCmdExport(L, "objects", "dummy", l_objects_dummy);
#endif
#if (defined GTA_XBOX || defined SUPPORT_XBOX_SCRIPT || defined GTA_MOBILE || defined SUPPORT_MOBILE_SCRIPT)
	AddCmdExport(L, "cutscene", "markStart", l_cutscene_nothing);
	AddCmdExport(L, "cutscene", "markEnd", l_cutscene_nothing);
	AddCmdExport(L, "cutscene", "scroll", l_cutscene_nothing);
#endif

	// The commands whose cmd.NAME is Lua: the module method the generated
	// wrapper names is still here, with the body the case had.
	AddCmdExport(L, "script", "registerVigilanteLevel", l_script_registervigilantelevel);
	AddCmdExport(L, "script", "registerBestPosition", l_script_registerbestposition);
	AddCmdExport(L, "script", "getProgressPercentage", l_script_getprogresspercentage);
	AddCmdExport(L, "fx", "registerFireLevel", l_fx_registerfirelevel);
	AddCmdExport(L, "game", "isAustralianGame", l_game_isaustraliangame);
	AddCmdExport(L, "script", "do2dRectanglesCollide", l_script_do2drectanglescollide);
}
