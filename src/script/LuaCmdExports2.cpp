#include "common.h"
#include "ModelRegistry.h"

#include "Script.h"
#include "ScriptCommands.h"
#include "ScriptThreads.h"

#include "Boat.h"
#include "CarCtrl.h"
#include "Clock.h"
#include "Coronas.h"
#include "Cranes.h"
#include "CutsceneMgr.h"
#include "Darkel.h"
#include "Explosion.h"
#include "Fire.h"
#include "General.h"
#include "Garages.h"
#include "Heli.h"
#include "Messages.h"
#include "Pad.h"
#include "ParticleObject.h"
#include "PedType.h"
#include "Phones.h"
#include "Pickups.h"
#include "PointLights.h"
#include "Population.h"
#include "Pools.h"
#include "ProjectileInfo.h"
#include "Radar.h"
#include "Restart.h"
#include "Stats.h"
#include "Streaming.h"
#include "User.h"
#include "WaterLevel.h"
#include "Weather.h"
#include "Zones.h"
#include "GameLogic.h"
#include "Bike.h"
#include "Wanted.h"

#include "LuaCmdExports.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Opcodes 500..799: the bodies of src/control/Script3.cpp as methods on their
// modules. Each one is added with AddCmdExport, and the case is deleted from the
// ProcessCommands switch as its body moves here.
//
// The arguments arrive in the order OpcodeTable.inc gives them: an int is
// luaL_checkinteger, a float luaL_checknumber, and a text key is a string the
// bodies still look up the way they did, through s_directText. The result is
// returned instead of being left in a variable, and a question answers its
// boolean.

static int32
IntArg(lua_State *L, int n)
{
	return (int32)luaL_checkinteger(L, n);
}

static float
FloatArg(lua_State *L, int n)
{
	return (float)luaL_checknumber(L, n);
}

static CVector
VectorArg(lua_State *L, int first)
{
	return CVector(FloatArg(L, first), FloatArg(L, first + 1), FloatArg(L, first + 2));
}

// A coordinate the script gives: a z at or below the map floor is not a height,
// it says "the ground here", which is what most bodies in the block test for.
static CVector
GroundVectorArg(lua_State *L, int first)
{
	CVector v = VectorArg(L, first);
	if(v.z <= MAP_Z_LOW_LIMIT)
		v.z = CWorld::FindGroundZForCoord(v.x, v.y);
	return v;
}

// The id the bodies that highlight a debug area or own a corona hand over. They
// used the address of the one script object the direct command runner kept; a
// call from Lua has the same single owner.
static char s_cmdOwner;
static uintptr
CmdOwner(void)
{
	return (uintptr)&s_cmdOwner;
}

// The entity a handle names, or a Lua error: the bodies asserted the pointer,
// and the assert is the error - the same shape as LuaPeds.cpp's PedAt and
// LuaVehicles.cpp's VehicleAt. A negative handle is not an index, so it fails
// the way an empty slot does.
static CPed *
PedAt(lua_State *L, int index)
{
	int32 handle = IntArg(L, index);
	CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
	if(ped == nil)
		luaL_error(L, "peds: ped handle %d is gone", handle);
	return ped;
}

static CVehicle *
VehicleAt(lua_State *L, int index)
{
	int32 handle = IntArg(L, index);
	CVehicle *car = handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
	if(car == nil)
		luaL_error(L, "vehicles: vehicle handle %d is gone", handle);
	return car;
}

static CObject *
ObjectAt(lua_State *L, int index)
{
	int32 handle = IntArg(L, index);
	CObject *object = handle >= 0 ? CPools::GetObjectPool()->GetAt(handle) : nil;
	if(object == nil)
		luaL_error(L, "objects: object handle %d is gone", handle);
	return object;
}

// Player N's ped: he has none between a death and the respawn, and the opcodes
// that touch one asserted it.
static CPlayerPed *
PlayerPedAt(lua_State *L, int index)
{
	int32 player = IntArg(L, index);
	CPlayerPed *ped = player >= 0 && player < NUMPLAYERS ? CWorld::Players[player].m_pPed : nil;
	if(ped == nil)
		luaL_error(L, "player: %d has no ped", player);
	return ped;
}

// CRunningScript::ThisIsAValidRandomPed, as a plain function of the four
// filters GET_RANDOM_CHAR_IN_ZONE gives it.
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

// CRunningScript::CheckDamagedWeaponType, as a plain function of its two
// arguments: the bodies that ask "was it a melee weapon" need the answer, not
// the script.
static bool
DamagedWeaponMatches(int32 actual, int32 type)
{
	if(actual == -1)
		return false;

	if(type == WEAPONTYPE_ANYMELEE){
		if(actual <= WEAPONTYPE_CHAINSAW)
			return true;
		if(actual >= WEAPONTYPE_GRENADE && actual <= WEAPONTYPE_UNIDENTIFIED)
			return false;
		return false;
	}

	if(type != WEAPONTYPE_ANYWEAPON)
		return false;

	switch(actual){
	case WEAPONTYPE_UNARMED:
	case WEAPONTYPE_BRASSKNUCKLE:
	case WEAPONTYPE_SCREWDRIVER:
	case WEAPONTYPE_GOLFCLUB:
	case WEAPONTYPE_NIGHTSTICK:
	case WEAPONTYPE_KNIFE:
	case WEAPONTYPE_BASEBALLBAT:
	case WEAPONTYPE_HAMMER:
	case WEAPONTYPE_CLEAVER:
	case WEAPONTYPE_MACHETE:
	case WEAPONTYPE_KATANA:
	case WEAPONTYPE_CHAINSAW:
	case WEAPONTYPE_GRENADE:
	case WEAPONTYPE_DETONATOR_GRENADE:
	case WEAPONTYPE_TEARGAS:
	case WEAPONTYPE_MOLOTOV:
	case WEAPONTYPE_ROCKET:
	case WEAPONTYPE_COLT45:
	case WEAPONTYPE_PYTHON:
	case WEAPONTYPE_SHOTGUN:
	case WEAPONTYPE_SPAS12_SHOTGUN:
	case WEAPONTYPE_STUBBY_SHOTGUN:
	case WEAPONTYPE_TEC9:
	case WEAPONTYPE_UZI:
	case WEAPONTYPE_SILENCED_INGRAM:
	case WEAPONTYPE_MP5:
	case WEAPONTYPE_M4:
	case WEAPONTYPE_RUGER:
	case WEAPONTYPE_SNIPERRIFLE:
	case WEAPONTYPE_LASERSCOPE:
	case WEAPONTYPE_ROCKETLAUNCHER:
	case WEAPONTYPE_FLAMETHROWER:
	case WEAPONTYPE_M60:
	case WEAPONTYPE_MINIGUN:
	case WEAPONTYPE_DETONATOR:
	case WEAPONTYPE_HELICANNON:
	case WEAPONTYPE_CAMERA:
	case WEAPONTYPE_EXPLOSION:
	case WEAPONTYPE_UZI_DRIVEBY:
		return true;
	case WEAPONTYPE_HEALTH:
	case WEAPONTYPE_ARMOUR:
	case WEAPONTYPE_RAMMEDBYCAR:
	case WEAPONTYPE_RUNOVERBYCAR:
	case WEAPONTYPE_DROWNING:
	case WEAPONTYPE_FALL:
	case WEAPONTYPE_UNIDENTIFIED:
		return false;
	}

	return false;
}

// GET_PLAYER_CHAR: the player's own ped, as a handle.
static int
l_player_getchar(lua_State *L)
{
	CPlayerPed *pPed = PlayerPedAt(L, 1);
	lua_pushinteger(L, CPools::GetPedPool()->GetIndex(pPed));
	return 1;
}

// CANCEL_OVERRIDE_RESTART: forget the restart the script put in place.
static int
l_script_canceloverriderestart(lua_State *L)
{
	(void)L;
	CRestart::CancelOverrideRestart();
	return 0;
}

// SET_POLICE_IGNORE_PLAYER: the cops leave this player alone, and looking away
// for the first time stops the law enforcers that are already after him.
static int
l_player_setpoliceignore(lua_State *L)
{
	CPlayerPed *pPed = PlayerPedAt(L, 1);
	if(IntArg(L, 2)){
		pPed->m_pWanted->m_bIgnoredByCops = true;
		CWorld::StopAllLawEnforcersInTheirTracks();
	}else
		pPed->m_pWanted->m_bIgnoredByCops = false;
	return 0;
}

// START_KILL_FRENZY: the message key first, then the weapon, how many, how long
// and the rest of CDarkel's own arguments.
static int
l_script_startkillfrenzy(lua_State *L)
{
	CRunningScript::s_directText = luaL_checkstring(L, 1);
	wchar *text = CTheScripts::GetTextByKeyFromScript();
	CDarkel::StartFrenzy((eWeaponType)IntArg(L, 2), IntArg(L, 3), IntArg(L, 4),
		IntArg(L, 5), text, IntArg(L, 6), IntArg(L, 7), IntArg(L, 8),
		IntArg(L, 9) != 0, false);
	CRunningScript::s_directText = nil;
	return 0;
}

// READ_KILL_FRENZY_STATUS: the frenzy's own counter.
static int
l_stats_readkillfrenzystatus(lua_State *L)
{
	(void)L;
	lua_pushinteger(L, CDarkel::ReadStatus());
	return 1;
}

// What "the player" means to the LOCATE_*_CAR_* bodies: anywhere, on foot, or
// in a car.
enum eLocateMeans
{
	LOCATE_ANY_MEANS,
	LOCATE_ON_FOOT,
	LOCATE_IN_CAR
};

static bool
LocateMeansHolds(CPed *pPed, eLocateMeans means)
{
	switch(means){
	case LOCATE_ANY_MEANS: return true;
	case LOCATE_ON_FOOT: return !pPed->bInVehicle;
	case LOCATE_IN_CAR: return pPed->bInVehicle;
	}
	script_assert(false);
	return false;
}

// LOCATE_PLAYER_*_CAR_2D/3D: the box around a car, and whether the player is in
// it. Every one of the six is this body with the command deciding 2D or 3D and
// what the player has to be doing (CRunningScript::IsPlayerInAreaAroundCar).
static int
PlayerAroundCar(lua_State *L, eLocateMeans means, bool b3D)
{
	CPlayerInfo *pPlayerInfo = &CWorld::Players[IntArg(L, 1)];
	CVehicle *pTarget = VehicleAt(L, 2);
	CVector pos = pPlayerInfo->GetPos();
	float X = pTarget->GetPosition().x;
	float Y = pTarget->GetPosition().y;
	float Z = pTarget->GetPosition().z;
	float dX = FloatArg(L, 3);
	float dY = FloatArg(L, 4);
	float dZ = 0.0f;
	bool debug;
	if(b3D){
		dZ = FloatArg(L, 5);
		debug = IntArg(L, 6) != 0;
	}else
		debug = IntArg(L, 5) != 0;

	bool inArea;
	if(b3D)
		inArea = X - dX <= pos.x &&
			X + dX >= pos.x &&
			Y - dY <= pos.y &&
			Y + dY >= pos.y &&
			Z - dZ <= pos.z &&
			Z + dZ >= pos.z;
	else
		inArea = X - dX <= pos.x &&
			X + dX >= pos.x &&
			Y - dY <= pos.y &&
			Y + dY >= pos.y;

	bool result = inArea && LocateMeansHolds(pPlayerInfo->m_pPed, means);
	if(debug)
		CTheScripts::HighlightImportantArea(CmdOwner(), X - dX, Y - dY, X + dX, Y + dY,
			b3D ? Z : MAP_Z_LOW_LIMIT);
	if(CTheScripts::DbgFlag){
		if(b3D)
			CTheScripts::DrawDebugCube(X - dX, Y - dY, Z - dZ, X + dX, Y + dY, Z + dZ);
		else
			CTheScripts::DrawDebugSquare(X - dX, Y - dY, X + dX, Y + dY);
	}
	lua_pushboolean(L, result);
	return 1;
}

static int l_player_locateanymeanscar2d(lua_State *L) { return PlayerAroundCar(L, LOCATE_ANY_MEANS, false); }
static int l_player_locateonfootcar2d(lua_State *L) { return PlayerAroundCar(L, LOCATE_ON_FOOT, false); }
static int l_player_locateincarcar2d(lua_State *L) { return PlayerAroundCar(L, LOCATE_IN_CAR, false); }
static int l_player_locateanymeanscar3d(lua_State *L) { return PlayerAroundCar(L, LOCATE_ANY_MEANS, true); }
static int l_player_locateonfootcar3d(lua_State *L) { return PlayerAroundCar(L, LOCATE_ON_FOOT, true); }
static int l_player_locateincarcar3d(lua_State *L) { return PlayerAroundCar(L, LOCATE_IN_CAR, true); }

// LOCATE_CHAR_*_CAR_2D/3D: the same box, with a character instead of the player
// (CRunningScript::IsCharInAreaAroundCar).
static int
CharAroundCar(lua_State *L, eLocateMeans means, bool b3D)
{
	CPed *pPed = PedAt(L, 1);
	CVehicle *pTarget = VehicleAt(L, 2);
	CVector pos = pPed->bInVehicle ? pPed->m_pMyVehicle->GetPosition() : pPed->GetPosition();
	float X = pTarget->GetPosition().x;
	float Y = pTarget->GetPosition().y;
	float Z = pTarget->GetPosition().z;
	float dX = FloatArg(L, 3);
	float dY = FloatArg(L, 4);
	float dZ = 0.0f;
	bool debug;
	if(b3D){
		dZ = FloatArg(L, 5);
		debug = IntArg(L, 6) != 0;
	}else
		debug = IntArg(L, 5) != 0;

	bool inArea;
	if(b3D)
		inArea = X - dX <= pos.x &&
			X + dX >= pos.x &&
			Y - dY <= pos.y &&
			Y + dY >= pos.y &&
			Z - dZ <= pos.z &&
			Z + dZ >= pos.z;
	else
		inArea = X - dX <= pos.x &&
			X + dX >= pos.x &&
			Y - dY <= pos.y &&
			Y + dY >= pos.y;

	bool result = inArea && LocateMeansHolds(pPed, means);
	if(debug)
#ifdef FIX_BUGS
		CTheScripts::HighlightImportantArea(CmdOwner(), X - dX, Y - dY, X + dX, Y + dY,
			b3D ? Z : MAP_Z_LOW_LIMIT);
#else
		CTheScripts::HighlightImportantArea(CmdOwner(), X - dX, Y - dY, X + dX, Y + dX,
			b3D ? Z : MAP_Z_LOW_LIMIT);
#endif
	if(CTheScripts::DbgFlag){
		if(b3D)
			CTheScripts::DrawDebugCube(X - dX, Y - dY, Z - dZ, X + dX, Y + dY, Z + dZ);
		else
			CTheScripts::DrawDebugSquare(X - dX, Y - dY, X + dX, Y + dY);
	}
	lua_pushboolean(L, result);
	return 1;
}

static int l_peds_locateanymeanscar2d(lua_State *L) { return CharAroundCar(L, LOCATE_ANY_MEANS, false); }
static int l_peds_locateonfootcar2d(lua_State *L) { return CharAroundCar(L, LOCATE_ON_FOOT, false); }
static int l_peds_locateincarcar2d(lua_State *L) { return CharAroundCar(L, LOCATE_IN_CAR, false); }
static int l_peds_locateanymeanscar3d(lua_State *L) { return CharAroundCar(L, LOCATE_ANY_MEANS, true); }
static int l_peds_locateonfootcar3d(lua_State *L) { return CharAroundCar(L, LOCATE_ON_FOOT, true); }
static int l_peds_locateincarcar3d(lua_State *L) { return CharAroundCar(L, LOCATE_IN_CAR, true); }

// GENERATE_RANDOM_FLOAT_IN_RANGE: CGeneral's own stream, which is the one the
// byte code used.
static int
l_game_generaterandomfloatinrange(lua_State *L)
{
	lua_pushnumber(L, CGeneral::GetRandomNumberInRange(FloatArg(L, 1), FloatArg(L, 2)));
	return 1;
}

// LOCK_CAR_DOORS: the car's door lock, which is not the object API's locked
// flag.
static int
l_vehicles_lockdoors(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	pVehicle->m_nDoorLock = (eCarLock)IntArg(L, 2);
	return 0;
}

// EXPLODE_CAR: the car blows up, with no one to blame.
static int
l_vehicles_explode(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	pVehicle->BlowUpCar(nil);
	return 0;
}

// ADD_EXPLOSION: the position, then the type. (The hait2 branch of the body is
// inside SIMPLER_MISSIONS, which this build does not define.)
static int
l_fx_addexplosion(lua_State *L)
{
	CExplosion::AddExplosion(nil, nil, (eExplosionType)IntArg(L, 4), VectorArg(L, 1), 0, true);
	return 0;
}

// TURN_CHAR_TO_FACE_CHAR: face the other character, unless the source is in a
// car, where the body leaves the heading alone.
static int
l_peds_turntoface(lua_State *L)
{
	CPed *pSourcePed = CPools::GetPedPool()->GetAt(IntArg(L, 1));
	CPed *pTargetPed = CPools::GetPedPool()->GetAt(IntArg(L, 2));
	CVehicle *pVehicle = pSourcePed->bInVehicle ? pSourcePed->m_pMyVehicle : nil;
	CVector2D sourcePos = pSourcePed->bInVehicle ? pVehicle->GetPosition() : pSourcePed->GetPosition();
	CVector2D targetPos = pTargetPed->bInVehicle ? pTargetPed->m_pMyVehicle->GetPosition() : pTargetPed->GetPosition();
	float angle = CGeneral::GetATanOfXY(sourcePos.x - targetPos.x, sourcePos.y - targetPos.y) + HALFPI;
	if(angle > TWOPI)
		angle -= TWOPI;
	if(!pVehicle){
		pSourcePed->m_fRotationCur = angle;
		pSourcePed->m_fRotationDest = angle;
		pSourcePed->SetHeading(angle);
	}
	return 0;
}

// TURN_CHAR_TO_FACE_PLAYER: the same, the target being player N's ped.
static int
l_player_turnchartoface(lua_State *L)
{
	CPed *pSourcePed = CPools::GetPedPool()->GetAt(IntArg(L, 1));
	CPed *pTargetPed = CWorld::Players[IntArg(L, 2)].m_pPed;
	CVehicle *pVehicle = pSourcePed->bInVehicle ? pSourcePed->m_pMyVehicle : nil;
	CVector2D sourcePos = pSourcePed->bInVehicle ? pVehicle->GetPosition() : pSourcePed->GetPosition();
	CVector2D targetPos = pTargetPed->bInVehicle ? pTargetPed->m_pMyVehicle->GetPosition() : pTargetPed->GetPosition();
	float angle = CGeneral::GetATanOfXY(sourcePos.x - targetPos.x, sourcePos.y - targetPos.y) + HALFPI;
	if(angle > TWOPI)
		angle -= TWOPI;
	if(!pVehicle){
		pSourcePed->m_fRotationCur = angle;
		pSourcePed->m_fRotationDest = angle;
		pSourcePed->SetHeading(angle);
	}
	return 0;
}

// TURN_PLAYER_TO_FACE_CHAR: the same, the source being player N's ped.
static int
l_player_turntofacechar(lua_State *L)
{
	CPed *pSourcePed = CWorld::Players[IntArg(L, 1)].m_pPed;
	CPed *pTargetPed = CPools::GetPedPool()->GetAt(IntArg(L, 2));
	CVehicle *pVehicle = pSourcePed->bInVehicle ? pSourcePed->m_pMyVehicle : nil;
	CVector2D sourcePos = pSourcePed->bInVehicle ? pVehicle->GetPosition() : pSourcePed->GetPosition();
	CVector2D targetPos = pTargetPed->bInVehicle ? pTargetPed->m_pMyVehicle->GetPosition() : pTargetPed->GetPosition();
	float angle = CGeneral::GetATanOfXY(sourcePos.x - targetPos.x, sourcePos.y - targetPos.y) + HALFPI;
	if(angle > TWOPI)
		angle -= TWOPI;
	if(!pVehicle){
		pSourcePed->m_fRotationCur = angle;
		pSourcePed->m_fRotationDest = angle;
		pSourcePed->SetHeading(angle);
	}
	return 0;
}

// SET_CHAR_OBJ_GOTO_COORD_ON_FOOT: walk to the coordinate at the ground under
// it.
static int
l_peds_setobjgotocoordonfoot(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	CVector target;
	target.x = FloatArg(L, 2);
	target.y = FloatArg(L, 3);
	target.z = CWorld::FindGroundZForCoord(target.x, target.y);
	pPed->bScriptObjectiveCompleted = false;
	pPed->SetObjective(OBJECTIVE_GOTO_AREA_ON_FOOT, target);
	return 0;
}

// SET_TAXI_LIGHTS: the taxi sign on a car.
static int
l_fx_settaxilights(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	script_assert(pVehicle->m_vehType == VEHICLE_TYPE_CAR);
	((CAutomobile*)pVehicle)->SetTaxiLight(IntArg(L, 2) != 0);
	return 0;
}

// SET_GARAGE: one garage, from its two corners and the rest of CGarages' own
// arguments, and the index it was given.
static int
l_world_setgarage(lua_State *L)
{
	float infX = FloatArg(L, 1);
	float infY = FloatArg(L, 2);
	float infZ = FloatArg(L, 3);
	float X2 = FloatArg(L, 4);
	float Y2 = FloatArg(L, 5);
	float supX = FloatArg(L, 6);
	float supY = FloatArg(L, 7);
	float supZ = FloatArg(L, 8);
	lua_pushinteger(L, CGarages::AddOne(infX, infY, infZ, X2, Y2, supX, supY, supZ, IntArg(L, 9), 0));
	return 1;
}

// SET_TARGET_CAR_FOR_MISSION_GARAGE: which car the garage waits for. A negative
// handle means no car.
static int
l_vehicles_settargetformissiongarage(lua_State *L)
{
	int32 garage = IntArg(L, 1);
	int32 handle = IntArg(L, 2);
	CVehicle *pTarget;
	if(handle >= 0){
		pTarget = VehicleAt(L, 2);
	}else
		pTarget = nil;
	CGarages::SetTargetCarForMissonGarage(garage, pTarget);
	return 0;
}

// IS_CAR_IN_MISSION_GARAGE: has the garage taken its car already.
static int
l_vehicles_isinmissiongarage(lua_State *L)
{
	lua_pushboolean(L, CGarages::HasCarBeenDroppedOffYet(IntArg(L, 1)));
	return 1;
}

// APPLY_BRAKES_TO_PLAYERS_CAR: the pad's own brake flag.
static int
l_vehicles_applybrakestoplayers(lua_State *L)
{
	CPad::GetPad(IntArg(L, 1))->bApplyBrakes = (IntArg(L, 2) != 0);
	return 0;
}

// GET_PLAYER_HEALTH: the health he has left, as the int32 the body stored.
static int
l_player_gethealth(lua_State *L)
{
	CPed *pPed = PlayerPedAt(L, 1);
	lua_pushinteger(L, (int32)pPed->m_fHealth);
	return 1;
}

// SWITCH_PED_ROADS_ON/OFF: the ped road nodes in a box, which the body orders
// before handing over.
static int
SwitchPedRoads(lua_State *L, bool off)
{
	float infX = FloatArg(L, 1);
	float infY = FloatArg(L, 2);
	float infZ = FloatArg(L, 3);
	float supX = FloatArg(L, 4);
	float supY = FloatArg(L, 5);
	float supZ = FloatArg(L, 6);
	if(infX > supX){
		infX = FloatArg(L, 4);
		supX = FloatArg(L, 1);
	}
	if(infY > supY){
		infY = FloatArg(L, 5);
		supY = FloatArg(L, 2);
	}
	if(infZ > supZ){
		infZ = FloatArg(L, 6);
		supZ = FloatArg(L, 3);
	}
	ThePaths.SwitchPedRoadsOffInArea(infX, supX, infY, supY, infZ, supZ, off);
	return 0;
}

static int l_peds_switchroads(lua_State *L) { return SwitchPedRoads(L, false); }
static int l_peds_switchroadsoff(lua_State *L) { return SwitchPedRoads(L, true); }

// CHAR_LOOK_AT_CHAR_ALWAYS: the source looks at the target for a minute, which
// is the body's own 60000.
static int
l_peds_lookatalways(lua_State *L)
{
	CPed *pSourcePed = PedAt(L, 1);
	CPed *pTargetPed = PedAt(L, 2);
	pSourcePed->SetLookFlag(pTargetPed, true);
	pSourcePed->SetLookTimer(60000);
	return 0;
}

// CHAR_LOOK_AT_PLAYER_ALWAYS: the target is player N's ped.
static int
l_player_charlookatalways(lua_State *L)
{
	CPed *pSourcePed = PedAt(L, 1);
	CPed *pTargetPed = PlayerPedAt(L, 2);
	pSourcePed->SetLookFlag(pTargetPed, true);
	pSourcePed->SetLookTimer(60000);
	return 0;
}

// PLAYER_LOOK_AT_CHAR_ALWAYS: the source is player N's ped.
static int
l_player_lookatcharalways(lua_State *L)
{
	CPed *pSourcePed = PlayerPedAt(L, 1);
	CPed *pTargetPed = PedAt(L, 2);
	pSourcePed->SetLookFlag(pTargetPed, true);
	pSourcePed->SetLookTimer(60000);
	return 0;
}

// STOP_CHAR_LOOKING: drop the look, and leave the look state if that is where
// the character is.
static int
l_peds_stoplooking(lua_State *L)
{
	CPed *pSourcePed = PedAt(L, 1);
	pSourcePed->ClearLookFlag();
	pSourcePed->bKeepTryingToLook = false;
	if(pSourcePed->GetPedState() == PED_LOOK_HEADING || pSourcePed->GetPedState() == PED_LOOK_ENTITY)
		pSourcePed->RestorePreviousState();
	return 0;
}

// STOP_PLAYER_LOOKING: the same for player N's ped.
static int
l_player_stoplooking(lua_State *L)
{
	CPed *pSourcePed = PlayerPedAt(L, 1);
	pSourcePed->ClearLookFlag();
	pSourcePed->bKeepTryingToLook = false;
	if(pSourcePed->GetPedState() == PED_LOOK_HEADING || pSourcePed->GetPedState() == PED_LOOK_ENTITY)
		pSourcePed->RestorePreviousState();
	return 0;
}

// SET_GANG_PED_MODELS: the two models a gang's members are made of.
static int
l_peds_setgangmodels(lua_State *L)
{
	CGangs::SetGangPedModels(IntArg(L, 1), IntArg(L, 2), IntArg(L, 3));
	return 0;
}

// SET_GANG_CAR_MODEL: the car a gang drives.
static int
l_peds_setgangcarmodel(lua_State *L)
{
	CGangs::SetGangVehicleModel(IntArg(L, 1), IntArg(L, 2));
	return 0;
}

// SET_GANG_WEAPONS: the two weapons a gang carries.
static int
l_peds_setgangweapons(lua_State *L)
{
	CGangs::SetGangWeapons(IntArg(L, 1), (eWeaponType)IntArg(L, 2), (eWeaponType)IntArg(L, 3));
	return 0;
}

// SET_CHAR_OBJ_RUN_TO_COORD: run to the coordinate, at the ground under it.
static int
l_peds_setobjruntocoord(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	CVector pos;
	pos.x = FloatArg(L, 2);
	pos.y = FloatArg(L, 3);
	pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	pPed->bScriptObjectiveCompleted = false;
	pPed->SetObjective(OBJECTIVE_RUN_TO_AREA, pos);
	return 0;
}

// LOAD_SPECIAL_CHARACTER: a character model in one of the special slots. The
// name is the text key the script gave, lowered, as the body did it.
static int
l_script_loadspecialcharacter(lua_State *L)
{
	int32 slot = IntArg(L, 1);
	CRunningScript::s_directText = luaL_checkstring(L, 2);
	char name[KEY_LENGTH_IN_SCRIPT];
	CTheScripts::ReadTextLabelFromScript(name);
	for(int i = 0; i < KEY_LENGTH_IN_SCRIPT && name[i]; i++)
		name[i] = tolower(name[i]);
	CStreaming::RequestSpecialChar(slot - 1, name, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_SCRIPTOWNED);
	CRunningScript::s_directText = nil;
	return 0;
}

// HAS_SPECIAL_CHARACTER_LOADED: the slot is ready.
static int
l_script_hasspecialcharacterloaded(lua_State *L)
{
	lua_pushboolean(L, CStreaming::HasSpecialCharLoaded(IntArg(L, 1) - 1));
	return 1;
}

// IS_PLAYER_IN_REMOTE_MODE: the player is being driven from elsewhere.
static int
l_player_isinremotemode(lua_State *L)
{
	lua_pushboolean(L, CWorld::Players[IntArg(L, 1)].IsPlayerInRemoteMode());
	return 1;
}

// SET_CHAR_PERSONALITY: the stats a character's behaviour comes from.
static int
l_peds_setpersonality(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	pPed->SetPedStats((ePedStats)IntArg(L, 2));
	return 0;
}

// SET_CUTSCENE_OFFSET: where the cutscene's own coordinates start.
static int
l_cutscene_setoffset(lua_State *L)
{
	CCutsceneMgr::SetCutsceneOffset(CVector(FloatArg(L, 1), FloatArg(L, 2), FloatArg(L, 3)));
	return 0;
}

// SET_ANIM_GROUP_FOR_CHAR: the animation group a character moves in.
static int
l_peds_setanimgroup(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	pPed->m_animGroup = (AssocGroupId)IntArg(L, 2);
	return 0;
}

// GRAB_PHONE: the phone's own pickup, and the index it answers with.
static int
l_script_grabphone(lua_State *L)
{
	lua_pushinteger(L, gPhoneInfo.GrabPhone(FloatArg(L, 1), FloatArg(L, 2)));
	return 1;
}

// TURN_PHONE_OFF: the phone stops repeating its message.
static int
l_script_turnphoneoff(lua_State *L)
{
	gPhoneInfo.SetPhoneMessage_JustOnce(IntArg(L, 1), nil, nil, nil, nil, nil, nil);
	return 0;
}

// DRAW_CORONA: a corona at the position, at the ground if the z says so. The
// body reads its size, flare, reflection and colours from the arguments in
// that order.
static int
l_fx_drawcorona(lua_State *L)
{
	CVector pos = GroundVectorArg(L, 1);
	CCoronas::RegisterCorona(CmdOwner(), IntArg(L, 7), IntArg(L, 8), IntArg(L, 9),
		255, pos, FloatArg(L, 4), 450.0f, IntArg(L, 5), IntArg(L, 6), 1, 0, 0, 0.0f);
	return 0;
}

// DRAW_LIGHT: a point light of the colour the three bytes name.
static int
l_fx_drawlight(lua_State *L)
{
	CPointLights::AddLight(0, CVector(FloatArg(L, 1), FloatArg(L, 2), FloatArg(L, 3)),
		CVector(0.0f, 0.0f, 0.0f), 12.0f,
		IntArg(L, 4) / 255.0f, IntArg(L, 5) / 255.0f, IntArg(L, 6) / 255.0f, 0, true);
	return 0;
}

// SET_CHAR_HEED_THREATS: whether threats make the character react.
static int
l_peds_setheedthreats(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	pPed->bRespondsToThreats = (IntArg(L, 2) != 0);
	return 0;
}

// SET_PLAYER_HEED_THREATS: the same for player N's ped.
static int
l_player_setheedthreats(lua_State *L)
{
	CPed *pPed = PlayerPedAt(L, 1);
	pPed->bRespondsToThreats = (IntArg(L, 2) != 0);
	return 0;
}

// GET_CONTROLLER_MODE: the pad's mode, which the PC build only reports when the
// controller switch says to.
static int
l_script_getcontrollermode(lua_State *L)
{
	(void)L;
#ifdef GTA_PC
#ifdef DETECT_PAD_INPUT_SWITCH
	lua_pushinteger(L, CPad::IsAffectedByController ? CPad::GetPad(0)->Mode : 0);
#else
	lua_pushinteger(L, 0);
#endif
#else
	lua_pushinteger(L, CPad::GetPad(0)->Mode);
#endif
	return 1;
}

// SET_CAN_RESPRAY_CAR: a zero lets the car be resprayed, which is the opposite
// of what the argument reads like.
static int
l_vehicles_setcanrespray(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	// they DO call this for bikes, we don't really want to destroy the structure...
#ifdef FIX_BUGS
	if(pVehicle->m_vehType == VEHICLE_TYPE_CAR)
#endif
		((CAutomobile*)pVehicle)->bFixedColour = (IntArg(L, 2) == 0);
	return 0;
}

// UNLOAD_SPECIAL_CHARACTER: the slot no longer needs its model.
static int
l_script_unloadspecialcharacter(lua_State *L)
{
	CStreaming::SetMissionDoesntRequireSpecialChar(IntArg(L, 1) - 1);
	return 0;
}

// RESET_NUM_OF_MODELS_KILLED_BY_PLAYER: CDarkel's per-model tally goes back to
// zero.
static int
l_player_resetnumofmodelskilled(lua_State *L)
{
	(void)L;
	CDarkel::ResetModelsKilledByPlayer();
	return 0;
}

// GET_NUM_OF_MODELS_KILLED_BY_PLAYER: how many of that model the player killed.
static int
l_player_getnumofmodelskilled(lua_State *L)
{
	lua_pushinteger(L, CDarkel::QueryModelsKilledByPlayer(IntArg(L, 1)));
	return 1;
}

// CREATE_OBJECT_NO_OFFSET: an object at exactly the coordinate, without the
// centre-of-mass offset the ordinary create adds.
static int
l_objects_createnooffset(lua_State *L)
{
	int32 model = IntArg(L, 1);
	int mi = model >= 0 ? CModelRegistry::ForScript(model) : CTheScripts::UsedObjectArray[-model].index;
	CObject *pObj = new CObject(mi, false);
	pObj->ObjectCreatedBy = MISSION_OBJECT;
	CVector pos = GroundVectorArg(L, 2);
	pObj->SetPosition(pos);
	pObj->SetOrientation(0.0f, 0.0f, 0.0f);
	pObj->GetMatrix().UpdateRW();
	pObj->UpdateRwFrame();
	CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(mi);
	if(pModelInfo->IsBuilding() && ((CSimpleModelInfo*)pModelInfo)->m_isBigBuilding)
		pObj->SetupBigBuilding();
	CTheScripts::ClearSpaceForMissionEntity(pos, pObj);
	CWorld::Add(pObj);
	int32 handle = CPools::GetObjectPool()->GetIndex(pObj);
	lua_pushinteger(L, handle);
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_OBJECT);
	return 1;
}

// IS_PLAYER_STOPPED: the player's ped is standing, not moving.
static int
l_player_isstopped(lua_State *L)
{
	CPlayerInfo *pPlayer = &CWorld::Players[IntArg(L, 1)];
	lua_pushboolean(L, CTheScripts::IsPlayerStopped(pPlayer));
	return 1;
}

// SET_CHAR_ONLY_DAMAGED_BY_PLAYER: nothing but the player can hurt the
// character.
static int
l_player_setcharonlydamaged(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	pPed->bOnlyDamagedByPlayer = (IntArg(L, 2) != 0);
	return 0;
}

// SET_CAR_ONLY_DAMAGED_BY_PLAYER: the same for a car.
static int
l_player_setcaronlydamaged(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	pVehicle->bOnlyDamagedByPlayer = (IntArg(L, 2) != 0);
	return 0;
}

// SET_CHAR_PROOFS: the five flags, in the order the arguments give them.
static int
l_peds_setproofs(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	pPed->bBulletProof = (IntArg(L, 2) != 0);
	pPed->bFireProof = (IntArg(L, 3) != 0);
	pPed->bExplosionProof = (IntArg(L, 4) != 0);
	pPed->bCollisionProof = (IntArg(L, 5) != 0);
	pPed->bMeleeProof = (IntArg(L, 6) != 0);
	return 0;
}

// SET_CAR_PROOFS: the same five on a car.
static int
l_vehicles_setproofs(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	pVehicle->bBulletProof = (IntArg(L, 2) != 0);
	pVehicle->bFireProof = (IntArg(L, 3) != 0);
	pVehicle->bExplosionProof = (IntArg(L, 4) != 0);
	pVehicle->bCollisionProof = (IntArg(L, 5) != 0);
	pVehicle->bMeleeProof = (IntArg(L, 6) != 0);
	return 0;
}

// The twelve IS_PLAYER_*_ANGLED_AREA_* commands: the rotated box with the
// player in it (CRunningScript::IsPlayerInAngledBox).
static int
PlayerInAngledBox(lua_State *L, eLocateMeans means, bool stopped, bool b3D)
{
	bool result = false;
	bool decided = false;
	CPlayerInfo *pPlayerInfo = &CWorld::Players[IntArg(L, 1)];
	if(stopped && !CTheScripts::IsPlayerStopped(pPlayerInfo)){
		result = false;
		decided = true;
	}

	float infX = FloatArg(L, 2);
	float infY = FloatArg(L, 3);
	float infZ = 0.0f;
	float supX, supY, supZ = 0.0f;
	float side2length;
	bool debug;
	if(b3D){
		infZ = FloatArg(L, 4);
		supX = FloatArg(L, 5);
		supY = FloatArg(L, 6);
		supZ = FloatArg(L, 7);
		if(infZ > supZ){
			infZ = FloatArg(L, 7);
			supZ = FloatArg(L, 4);
		}
		side2length = FloatArg(L, 8);
		debug = IntArg(L, 9) != 0;
	}else{
		supX = FloatArg(L, 4);
		supY = FloatArg(L, 5);
		side2length = FloatArg(L, 6);
		debug = IntArg(L, 7) != 0;
	}

	float initAngle = CGeneral::GetRadianAngleBetweenPoints(infX, infY, supX, supY) + HALFPI;
	while(initAngle < 0.0f)
		initAngle += TWOPI;
	while(initAngle > TWOPI)
		initAngle -= TWOPI;
	// it looks like the idea is to use a rectangle using the diagonal of the rectangle as
	// the side of new rectangle, with "length" being the length of second side
	float rotatedSupX = supX + side2length * Sin(initAngle);
	float rotatedSupY = supY - side2length * Cos(initAngle);
	float rotatedInfX = infX + side2length * Sin(initAngle);
	float rotatedInfY = infY - side2length * Cos(initAngle);
	float side1X = supX - infX;
	float side1Y = supY - infY;
	float side1Length = CVector2D(side1X, side1Y).Magnitude();
	float side2X = rotatedInfX - infX;
	float side2Y = rotatedInfY - infY;
	float side2Length = CVector2D(side2X, side2Y).Magnitude(); // == side2length?
	if(!decided){
		CVector pos = pPlayerInfo->GetPos();
		result = false;
		float X = pos.x - infX;
		float Y = pos.y - infY;
		float positionAlongSide1 = X * side1X / side1Length + Y * side1Y / side1Length;
		bool in_area = false;
		if(positionAlongSide1 >= 0.0f && positionAlongSide1 <= side1Length){
			float positionAlongSide2 = X * side2X / side2Length + Y * side2Y / side2Length;
			if(positionAlongSide2 >= 0.0f && positionAlongSide2 <= side2Length)
				in_area = !b3D || pos.z >= infZ && pos.z <= supZ;
		}

		if(in_area)
			result = LocateMeansHolds(pPlayerInfo->m_pPed, means);
	}

	if(debug)
		CTheScripts::HighlightImportantAngledArea(CmdOwner(), infX, infY, supX, supY,
			rotatedSupX, rotatedSupY, rotatedInfX, rotatedInfY, b3D ? (infZ + supZ) / 2 : MAP_Z_LOW_LIMIT);
	if(CTheScripts::DbgFlag){
		if(b3D)
			CTheScripts::DrawDebugAngledCube(infX, infY, infZ, supX, supY, supZ,
				rotatedSupX, rotatedSupY, rotatedInfX, rotatedInfY);
		else
			CTheScripts::DrawDebugAngledSquare(infX, infY, supX, supY,
				rotatedSupX, rotatedSupY, rotatedInfX, rotatedInfY);
	}
	lua_pushboolean(L, result);
	return 1;
}

static int l_player_isinangledarea2d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_ANY_MEANS, false, false); }
static int l_player_isinangledareaonfoot2d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_ON_FOOT, false, false); }
static int l_player_isinangledareaincar2d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_IN_CAR, false, false); }
static int l_player_isstoppedinangledarea2d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_ANY_MEANS, true, false); }
static int l_player_isstoppedinangledareaonfoot2d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_ON_FOOT, true, false); }
static int l_player_isstoppedinangledareaincar2d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_IN_CAR, true, false); }
static int l_player_isinangledarea3d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_ANY_MEANS, false, true); }
static int l_player_isinangledareaonfoot3d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_ON_FOOT, false, true); }
static int l_player_isinangledareaincar3d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_IN_CAR, false, true); }
static int l_player_isstoppedinangledarea3d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_ANY_MEANS, true, true); }
static int l_player_isstoppedinangledareaonfoot3d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_ON_FOOT, true, true); }
static int l_player_isstoppedinangledareaincar3d(lua_State *L) { return PlayerInAngledBox(L, LOCATE_IN_CAR, true, true); }

// IS_CAR_IN_WATER: the flag the physics sets, not a water level test.
static int
l_vehicles_isinwater(lua_State *L)
{
	CVehicle *pVehicle = CPools::GetVehiclePool()->GetAt(IntArg(L, 1));
	lua_pushboolean(L, pVehicle && pVehicle->bIsInWater);
	return 1;
}

// GET_CLOSEST_CHAR_NODE: the pedestrian node nearest the coordinate, at the
// ground under it.
static int
l_peds_getclosestnode(lua_State *L)
{
	CVector pos = GroundVectorArg(L, 1);
	CPathNode *pNode = &ThePaths.m_pathNodes[ThePaths.FindNodeClosestToCoors(pos, 1, 999999.9f, true)];
	CVector node = pNode->GetPosition();
	lua_pushnumber(L, node.x);
	lua_pushnumber(L, node.y);
	lua_pushnumber(L, node.z);
	return 3;
}

// GET_CLOSEST_CAR_NODE: the same on the car node table.
static int
l_vehicles_getclosestnode(lua_State *L)
{
	CVector pos = GroundVectorArg(L, 1);
	CVector node = ThePaths.FindNodeCoorsForScript(ThePaths.FindNodeClosestToCoors(pos, 0, 999999.9f, true, true));
	lua_pushnumber(L, node.x);
	lua_pushnumber(L, node.y);
	lua_pushnumber(L, node.z);
	return 3;
}

// CAR_GOTO_COORDINATES_ACCURATE: the road system first, the straight mission if
// it takes the car.
static int
l_vehicles_gotocoordinatesaccurate(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	CVector pos = GroundVectorArg(L, 2);
	pos.z += pVehicle->GetDistanceFromCentreOfMassToBaseOfModel();
	if(CCarCtrl::JoinCarWithRoadSystemGotoCoors(pVehicle, pos, false))
		pVehicle->AutoPilot.m_nCarMission = MISSION_GOTO_COORDS_STRAIGHT_ACCURATE;
	else
		pVehicle->AutoPilot.m_nCarMission = MISSION_GOTOCOORDS_ACCURATE;
	pVehicle->SetStatus(STATUS_PHYSICS);
	pVehicle->bEngineOn = true;
	pVehicle->AutoPilot.m_nCruiseSpeed = Max(1, pVehicle->AutoPilot.m_nCruiseSpeed);
	pVehicle->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
	return 0;
}

// IS_CAR_ON_SCREEN: the car's bound sphere is in the camera's view.
static int
l_vehicles_isonscreen(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	lua_pushboolean(L, TheCamera.IsSphereVisible(pVehicle->GetBoundCentre(), pVehicle->GetBoundRadius()));
	return 1;
}

// IS_CHAR_ON_SCREEN: the same for a character.
static int
l_peds_isonscreen(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	lua_pushboolean(L, TheCamera.IsSphereVisible(pPed->GetBoundCentre(), pPed->GetBoundRadius()));
	return 1;
}

// IS_OBJECT_ON_SCREEN: the same for an object.
static int
l_objects_isonscreen(lua_State *L)
{
	CObject *pObject = ObjectAt(L, 1);
	lua_pushboolean(L, TheCamera.IsSphereVisible(pObject->GetBoundCentre(), pObject->GetBoundRadius()));
	return 1;
}

// GET_GROUND_Z_FOR_3D_COORD: the ground under the coordinate, searched from the
// z it gives (not the 2D answer the plain world.groundZ is).
static int
l_world_getgroundzfor3dcoord(lua_State *L)
{
	bool success;
	float z = CWorld::FindGroundZFor3DCoord(FloatArg(L, 1), FloatArg(L, 2), FloatArg(L, 3), &success);
	lua_pushnumber(L, z);
	return 1;
}

// START_SCRIPT_FIRE: a fire the script owns, and the index that names it.
static int
l_fx_startscriptfire(lua_State *L)
{
	lua_pushinteger(L, gFireManager.StartScriptFire(GroundVectorArg(L, 1), nil, 0.8f, 1));
	return 1;
}

// IS_SCRIPT_FIRE_EXTINGUISHED: the fire is out.
static int
l_fx_isscriptfireextinguished(lua_State *L)
{
	lua_pushboolean(L, gFireManager.IsScriptFireExtinguish(IntArg(L, 1)));
	return 1;
}

// REMOVE_SCRIPT_FIRE: take the fire out of the world.
static int
l_fx_removescriptfire(lua_State *L)
{
	gFireManager.RemoveScriptFire(IntArg(L, 1));
	return 0;
}

// BOAT_GOTO_COORDS: the boat's autopilot swims to the coordinate.
static int
l_vehicles_gotocoords(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	script_assert(pVehicle->m_vehType == VEHICLE_TYPE_BOAT);
	CBoat *pBoat = (CBoat*)pVehicle;
	CVector pos = VectorArg(L, 2);
	if(pos.z <= MAP_Z_LOW_LIMIT)
		CWaterLevel::GetWaterLevel(pos.x, pos.y, pos.z, &pos.z, false);
	pBoat->AutoPilot.m_nCarMission = MISSION_GOTOCOORDS_ASTHECROWSWIMS;
	pBoat->AutoPilot.m_vecDestinationCoors = pos;
	pBoat->SetStatus(STATUS_PHYSICS);
	pBoat->bEngineOn = true;
	pBoat->AutoPilot.m_nCruiseSpeed = Max(1, pBoat->AutoPilot.m_nCruiseSpeed);
	pBoat->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
	return 0;
}

// BOAT_STOP: the boat stands still and its engine goes off.
static int
l_vehicles_stop(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	script_assert(pVehicle->m_vehType == VEHICLE_TYPE_BOAT);
	CBoat *pBoat = (CBoat*)pVehicle;
	pBoat->AutoPilot.m_nCarMission = MISSION_NONE;
	pBoat->SetStatus(STATUS_PHYSICS);
	pBoat->bEngineOn = false;
	pBoat->AutoPilot.m_nCruiseSpeed = 0;
	return 0;
}

// IS_PLAYER_SHOOTING_IN_AREA: the player is firing, and inside the box.
static int
l_player_isshootinginarea(lua_State *L)
{
	CPed *pPed = PlayerPedAt(L, 1);
	float x1 = FloatArg(L, 2);
	float y1 = FloatArg(L, 3);
	float x2 = FloatArg(L, 4);
	float y2 = FloatArg(L, 5);
	lua_pushboolean(L, pPed->bIsShooting && pPed->IsWithinArea(x1, y1, x2, y2));
	if(IntArg(L, 6))
		CTheScripts::HighlightImportantArea(CmdOwner(), x1, y1, x2, y2, MAP_Z_LOW_LIMIT);
	if(CTheScripts::DbgFlag)
		CTheScripts::DrawDebugSquare(x1, y1, x2, y2);
	return 1;
}

// IS_CHAR_SHOOTING_IN_AREA: the same for a character.
static int
l_peds_isshootinginarea(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	float x1 = FloatArg(L, 2);
	float y1 = FloatArg(L, 3);
	float x2 = FloatArg(L, 4);
	float y2 = FloatArg(L, 5);
	lua_pushboolean(L, pPed->bIsShooting && pPed->IsWithinArea(x1, y1, x2, y2));
	if(IntArg(L, 6))
		CTheScripts::HighlightImportantArea(CmdOwner(), x1, y1, x2, y2, MAP_Z_LOW_LIMIT);
	if(CTheScripts::DbgFlag)
		CTheScripts::DrawDebugSquare(x1, y1, x2, y2);
	return 1;
}

// IS_CURRENT_PLAYER_WEAPON: the weapon the player's ped is holding.
static int
l_player_iscurrentweapon(lua_State *L)
{
	CPed *pPed = PlayerPedAt(L, 1);
	lua_pushboolean(L, IntArg(L, 2) == pPed->GetWeapon()->m_eWeaponType);
	return 1;
}

// IS_CURRENT_CHAR_WEAPON: the same for a character.
static int
l_peds_iscurrentweapon(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	lua_pushboolean(L, IntArg(L, 2) == pPed->GetWeapon()->m_eWeaponType);
	return 1;
}

// SET_BOAT_CRUISE_SPEED: the autopilot's speed, stored where the engine keeps
// it.
static int
l_vehicles_setboatcruisespeed(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	script_assert(pVehicle->m_vehType == VEHICLE_TYPE_BOAT);
	CBoat *pBoat = (CBoat*)pVehicle;
	pBoat->AutoPilot.m_nCruiseSpeed = FloatArg(L, 2);
	return 0;
}

// GET_RANDOM_CHAR_IN_ZONE: a random character in the zone the key names, which
// the opcode takes over for the mission.
static int
l_peds_getrandominzone(lua_State *L)
{
	CRunningScript::s_directText = luaL_checkstring(L, 1);
	char zone[KEY_LENGTH_IN_SCRIPT];
	CTheScripts::ReadTextLabelFromScript(zone);
	int32 populationType = IntArg(L, 2);
	int32 gang = IntArg(L, 3);
	int32 pedType = IntArg(L, 4);
	CRunningScript::s_directText = nil;

	int nZone = CTheZones::FindZoneByLabelAndReturnIndex(zone, ZONE_DEFAULT);
	CZone *pZone = CTheZones::GetNavigationZone(nZone);
	int ped_handle = -1;
	CVector pos = FindPlayerCoors();
	int i = CPools::GetPedPool()->GetSize();
	while(--i && ped_handle == -1){
		CPed *pPed = CPools::GetPedPool()->GetSlot(i);
		if(!pPed)
			continue;
		if(CTheScripts::LastRandomPedId == CPools::GetPedPool()->GetIndex(pPed))
			continue;
		if(pPed->CharCreatedBy != RANDOM_CHAR)
			continue;
		if(!pPed->IsPedInControl())
			continue;
		if(pPed->bRemoveFromWorld)
			continue;
		if(pPed->bFadeOut)
			continue;
		if(pPed->m_nWaitState != WAITSTATE_FALSE)
			continue;
		if(!ValidRandomPedType(pPed->m_nPedType, populationType, gang, pedType))
			continue;
		if(pPed->bIsLeader || pPed->m_leader)
			continue;
		if(!CTheZones::PointLiesWithinZone(&pPed->GetPosition(), pZone))
			continue;
		if(pos.z - PED_FIND_Z_OFFSET > pPed->GetPosition().z)
			continue;
		if(pos.z + PED_FIND_Z_OFFSET < pPed->GetPosition().z)
			continue;
		bool found;
		CWorld::FindRoofZFor3DCoord(pos.x, pos.y, pos.z, &found);
		if(found)
			continue;
		ped_handle = CPools::GetPedPool()->GetIndex(pPed);
		CTheScripts::LastRandomPedId = ped_handle;
		pPed->CharCreatedBy = MISSION_CHAR;
		pPed->bRespondsToThreats = false;
		++CPopulation::ms_nTotalMissionPeds;
		if(CScriptThreads::CurrentIsMission())
			CTheScripts::MissionCleanUp.AddEntityToList(ped_handle, CLEANUP_CHAR);
	}
	lua_pushinteger(L, ped_handle);
	return 1;
}

// IS_PLAYER_IN_TAXI: the player is in a taxi.
static int
l_player_isintaxi(lua_State *L)
{
	CPed *pPed = PlayerPedAt(L, 1);
	lua_pushboolean(L, pPed->bInVehicle && pPed->m_pMyVehicle->IsTaxi());
	return 1;
}

// IS_PLAYER_SHOOTING: the player's ped is firing.
static int
l_player_isshooting(lua_State *L)
{
	CPed *pPed = PlayerPedAt(L, 1);
	lua_pushboolean(L, pPed->bIsShooting);
	return 1;
}

// IS_CHAR_SHOOTING: a character is firing.
static int
l_peds_isshooting(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	lua_pushboolean(L, pPed->bIsShooting);
	return 1;
}

// SET_CHAR_ACCURACY: how well the character shoots.
static int
l_peds_setaccuracy(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	pPed->m_wepAccuracy = IntArg(L, 2);
	return 0;
}

// GET_CAR_SPEED: the speed plus the move friction, in metres per second. The
// generated name is vehicles.getSpeed, which is already the car's velocity
// vector, so this one is getSpeedMps and the block file names it.
static int
l_vehicles_getspeedmps(lua_State *L)
{
	CVehicle *pVehicle = VehicleAt(L, 1);
	lua_pushnumber(L, pVehicle->GetSpeed().Magnitude() * GAME_SPEED_TO_METERS_PER_SECOND);
	return 1;
}

// LOAD_CUTSCENE: the cutscene files, by the name the key holds.
static int
l_cutscene_load(lua_State *L)
{
	CRunningScript::s_directText = luaL_checkstring(L, 1);
	char name[KEY_LENGTH_IN_SCRIPT];
	CTheScripts::ReadTextLabelFromScript(name);
	CCutsceneMgr::LoadCutsceneData(name);
	CRunningScript::s_directText = nil;
	return 0;
}

// CREATE_CUTSCENE_OBJECT: one object playing the cutscene's animation, as a
// handle.
static int
l_objects_createcutscene(lua_State *L)
{
	CCutsceneObject *pCutObj = CCutsceneMgr::CreateCutsceneObject(IntArg(L, 1));
	lua_pushinteger(L, CPools::GetObjectPool()->GetIndex(pCutObj));
	return 1;
}

// SET_CUTSCENE_ANIM: the animation name from the cutscene's IFP, on the object.
static int
l_cutscene_setanim(lua_State *L)
{
	CObject *pObject = ObjectAt(L, 1);
	CRunningScript::s_directText = luaL_checkstring(L, 2);
	char name[KEY_LENGTH_IN_SCRIPT];
	CTheScripts::ReadTextLabelFromScript(name);
	CCutsceneMgr::SetCutsceneAnim(name, pObject);
	CRunningScript::s_directText = nil;
	return 0;
}

// START_CUTSCENE: the load status the cutscene manager runs on.
static int
l_cutscene_start(lua_State *L)
{
	(void)L;
	CCutsceneMgr::ms_cutsceneLoadStatus = 1;
	return 0;
}

// GET_CUTSCENE_TIME: the cutscene's clock, in milliseconds.
static int
l_cutscene_gettime(lua_State *L)
{
	(void)L;
	lua_pushinteger(L, CCutsceneMgr::GetCutsceneTimeInMilleseconds());
	return 1;
}

// HAS_CUTSCENE_FINISHED: the camera spline has run to its end.
static int
l_cutscene_hasfinished(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, CCutsceneMgr::HasCutsceneFinished());
	return 1;
}

// CLEAR_CUTSCENE: drop the cutscene and everything it made.
static int
l_cutscene_clear(lua_State *L)
{
	(void)L;
	CCutsceneMgr::DeleteCutsceneData();
	return 0;
}

// CREATE_COLLECTABLE1: one of the hidden packages, at the ground plus the
// pickup offset.
static int
l_pickups_createcollectable1(lua_State *L)
{
	CVector pos = VectorArg(L, 1);
	if(pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y) + PICKUP_PLACEMENT_OFFSET;
	CPickups::GenerateNewOne(pos, MI_COLLECTABLE1, PICKUP_COLLECTABLE1, 0);
	return 0;
}

// SET_COLLECTABLE1_TOTAL: how many packages there are to find.
static int
l_pickups_setcollectable1total(lua_State *L)
{
	CWorld::Players[CWorld::PlayerInFocus].m_nTotalPackages = IntArg(L, 1);
	return 0;
}

// IS_CHAR_MODEL: the character is that model.
static int
l_peds_ismodel(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	lua_pushboolean(L, IntArg(L, 2) == pPed->GetModelIndex());
	return 1;
}

// LOAD_SPECIAL_MODEL: a model in a script's own special slot, by the key's
// name, lowered.
static int
l_streaming_loadspecial(lua_State *L)
{
	int32 slot = IntArg(L, 1);
	CRunningScript::s_directText = luaL_checkstring(L, 2);
	char name[KEY_LENGTH_IN_SCRIPT];
	CTheScripts::ReadTextLabelFromScript(name);
	for(int i = 0; i < KEY_LENGTH_IN_SCRIPT && name[i]; i++)
		name[i] = tolower(name[i]);
	CStreaming::RequestSpecialModel(slot, name, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_SCRIPTOWNED);
	CRunningScript::s_directText = nil;
	return 0;
}

// CREATE_CUTSCENE_HEAD: a head of its own for a cutscene object, or -1 when the
// manager refuses it.
static int
l_cutscene_createhead(lua_State *L)
{
	CObject *pObject = ObjectAt(L, 1);
	CCutsceneHead *pCutsceneHead = CCutsceneMgr::AddCutsceneHead(pObject, IntArg(L, 2));
	lua_pushinteger(L, pCutsceneHead ? CPools::GetObjectPool()->GetIndex(pCutsceneHead) : -1);
	return 1;
}

// SET_CUTSCENE_HEAD_ANIM: the face animation, out of the cutscene's own file.
static int
l_cutscene_setheadanim(lua_State *L)
{
	CObject *pObject = ObjectAt(L, 1);
	CRunningScript::s_directText = luaL_checkstring(L, 2);
	char name[KEY_LENGTH_IN_SCRIPT];
	CTheScripts::ReadTextLabelFromScript(name);
	CCutsceneMgr::SetHeadAnim(name, pObject);
	CRunningScript::s_directText = nil;
	return 0;
}

// GET_CAR_FORWARD_X: the car's forward, over its own 2D length. The body has no
// assert, and neither does this.
static int
l_vehicles_getforwardx(lua_State *L)
{
	CVehicle *pVehicle = CPools::GetVehiclePool()->GetAt(IntArg(L, 1));
	float forwardX = pVehicle->GetForward().x / pVehicle->GetForward().Magnitude2D();
	lua_pushnumber(L, forwardX);
	return 1;
}

// GET_CAR_FORWARD_Y: the y half of the same.
static int
l_vehicles_getforwardy(lua_State *L)
{
	CVehicle *pVehicle = CPools::GetVehiclePool()->GetAt(IntArg(L, 1));
	float forwardY = pVehicle->GetForward().y / pVehicle->GetForward().Magnitude2D();
	lua_pushnumber(L, forwardY);
	return 1;
}

// CHANGE_GARAGE_TYPE: a garage becomes another kind, the car model slot left
// empty.
static int
l_world_changegaragetype(lua_State *L)
{
	CGarages::ChangeGarageType(IntArg(L, 1), IntArg(L, 2), 0);
	return 0;
}

// PRINT_WITH_2_NUMBERS_NOW: the numbered message that replaces what is showing.
static int
l_messages_printwith2numbersnow(lua_State *L)
{
	CRunningScript::s_directText = luaL_checkstring(L, 1);
	wchar *text = CTheScripts::GetTextByKeyFromScript();
	int32 first = IntArg(L, 2);
	int32 second = IntArg(L, 3);
	int32 time = IntArg(L, 4);
	int32 pos = IntArg(L, 5);
	CMessages::AddMessageJumpQWithNumber(text, time, pos, first, second, -1, -1, -1, -1);
	CRunningScript::s_directText = nil;
	return 0;
}

// PLAYER_MADE_PROGRESS: a point of progress, which the game totals up.
static int
l_player_madeprogress(lua_State *L)
{
	CStats::ProgressMade += IntArg(L, 1);
	return 0;
}

// SET_PROGRESS_TOTAL: the total the progress is out of. The German game has two
// points fewer to find, which the body takes off here.
static int
l_script_setprogresstotal(lua_State *L)
{
	CStats::TotalProgressInGame = IntArg(L, 1);
	if(CGame::germanGame)
		CStats::TotalProgressInGame -= 2;
	return 0;
}

// REGISTER_JUMP_DISTANCE: the longest jump so far.
static int
l_script_registerjumpdistance(lua_State *L)
{
	CStats::MaximumJumpDistance = Max(CStats::MaximumJumpDistance, FloatArg(L, 1));
	return 0;
}

// REGISTER_JUMP_HEIGHT: the highest jump so far.
static int
l_script_registerjumpheight(lua_State *L)
{
	CStats::MaximumJumpHeight = Max(CStats::MaximumJumpHeight, FloatArg(L, 1));
	return 0;
}

// REGISTER_JUMP_FLIPS: the most flips so far.
static int
l_script_registerjumpflips(lua_State *L)
{
	CStats::MaximumJumpFlips = Max(CStats::MaximumJumpFlips, IntArg(L, 1));
	return 0;
}

// REGISTER_JUMP_SPINS: the most spins so far.
static int
l_script_registerjumpspins(lua_State *L)
{
	CStats::MaximumJumpSpins = Max(CStats::MaximumJumpSpins, IntArg(L, 1));
	return 0;
}

// REGISTER_JUMP_STUNT: the best stunt so far.
static int
l_script_registerjumpstunt(lua_State *L)
{
	CStats::BestStuntJump = Max(CStats::BestStuntJump, IntArg(L, 1));
	return 0;
}

// REGISTER_UNIQUE_JUMP_FOUND: one more unique jump.
static int
l_script_registeruniquejumpfound(lua_State *L)
{
	(void)L;
	++CStats::NumberOfUniqueJumpsFound;
	return 0;
}

// SET_UNIQUE_JUMPS_TOTAL: how many unique jumps there are.
static int
l_script_setuniquejumpstotal(lua_State *L)
{
	CStats::TotalNumberOfUniqueJumps = IntArg(L, 1);
	return 0;
}

// REGISTER_PASSENGER_DROPPED_OFF_TAXI: one more fare delivered.
static int
l_script_registerpassengerdroppedofftaxi(lua_State *L)
{
	(void)L;
	++CStats::PassengersDroppedOffWithTaxi;
	return 0;
}

// REGISTER_MONEY_MADE_TAXI: the fare, added to the taxi's takings.
static int
l_stats_registermoneymadetaxi(lua_State *L)
{
	CStats::MoneyMadeWithTaxi += IntArg(L, 1);
	return 0;
}

// REGISTER_MISSION_GIVEN: one more mission handed over.
static int
l_script_registermissiongiven(lua_State *L)
{
	(void)L;
	++CStats::MissionsGiven;
	return 0;
}

// REGISTER_MISSION_PASSED: the last mission's name, the counter and the rest of
// what the game records when one is passed.
static int
l_script_registermissionpassed(lua_State *L)
{
	CRunningScript::s_directText = luaL_checkstring(L, 1);
	char name[KEY_LENGTH_IN_SCRIPT];
	CTheScripts::ReadTextLabelFromScript(name);
	strncpy(CStats::LastMissionPassedName, name, KEY_LENGTH_IN_SCRIPT);
	++CStats::MissionsPassed;
	CStats::CheckPointReachedSuccessfully();
	CTheScripts::LastMissionPassedTime = CTimer::GetTimeInMilliseconds();
	CGameLogic::RemoveShortCutDropOffPointForMission();
	CRunningScript::s_directText = nil;
	return 0;
}

// SET_CHAR_RUNNING: the character runs rather than walks.
static int
l_peds_setrunning(lua_State *L)
{
	CPed *pPed = PedAt(L, 1);
	pPed->bIsRunning = (IntArg(L, 2) != 0);
	return 0;
}

// REMOVE_ALL_SCRIPT_FIRES: every fire a script made goes out.
static int
l_fx_removeallscriptfires(lua_State *L)
{
	(void)L;
	gFireManager.RemoveAllScriptFires();
	return 0;
}

// HAS_CHAR_BEEN_DAMAGED_BY_WEAPON: the last thing that hurt the character, with
// the two "any" weapon kinds answered by their own switch.
static int
l_peds_hasbeendamagedbyweapon(lua_State *L)
{
	CPed *pPed = CPools::GetPedPool()->GetAt(IntArg(L, 1));
	int32 weapon = IntArg(L, 2);
	bool result = false;
	if(!pPed)
		printf("HAS_CHAR_BEEN_DAMAGED_BY_WEAPON - Character doesn't exist\n");
	else{
		if(weapon == WEAPONTYPE_ANYMELEE || weapon == WEAPONTYPE_ANYWEAPON)
			result = DamagedWeaponMatches(pPed->m_lastWepDam, weapon);
		else
			result = weapon == pPed->m_lastWepDam;
	}
	lua_pushboolean(L, result);
	return 1;
}

// HAS_CAR_BEEN_DAMAGED_BY_WEAPON: the same for a car, which keeps its own last
// weapon.
static int
l_vehicles_hasbeendamagedbyweapon(lua_State *L)
{
	CVehicle *pVehicle = CPools::GetVehiclePool()->GetAt(IntArg(L, 1));
	int32 weapon = IntArg(L, 2);
	bool result = false;
	if(!pVehicle)
		printf("HAS_CAR_BEEN_DAMAGED_BY_WEAPON - Vehicle doesn't exist\n");
	else{
		if(weapon == WEAPONTYPE_ANYMELEE || weapon == WEAPONTYPE_ANYWEAPON)
			result = DamagedWeaponMatches(pVehicle->m_nLastWeaponDamage, weapon);
		else
			result = weapon == pVehicle->m_nLastWeaponDamage;
	}
	lua_pushboolean(L, result);
	return 1;
}

void
OpenCmdExports2(lua_State *L)
{
	AddCmdExport(L, "player", "getChar", l_player_getchar);
	AddCmdExport(L, "script", "cancelOverrideRestart", l_script_canceloverriderestart);
	AddCmdExport(L, "player", "setPoliceIgnore", l_player_setpoliceignore);
	AddCmdExport(L, "script", "startKillFrenzy", l_script_startkillfrenzy);
	AddCmdExport(L, "stats", "readKillFrenzyStatus", l_stats_readkillfrenzystatus);

	AddCmdExport(L, "player", "locateAnyMeansCar2d", l_player_locateanymeanscar2d);
	AddCmdExport(L, "player", "locateOnFootCar2d", l_player_locateonfootcar2d);
	AddCmdExport(L, "player", "locateInCarCar2d", l_player_locateincarcar2d);
	AddCmdExport(L, "player", "locateAnyMeansCar3d", l_player_locateanymeanscar3d);
	AddCmdExport(L, "player", "locateOnFootCar3d", l_player_locateonfootcar3d);
	AddCmdExport(L, "player", "locateInCarCar3d", l_player_locateincarcar3d);
	AddCmdExport(L, "peds", "locateAnyMeansCar2d", l_peds_locateanymeanscar2d);
	AddCmdExport(L, "peds", "locateOnFootCar2d", l_peds_locateonfootcar2d);
	AddCmdExport(L, "peds", "locateInCarCar2d", l_peds_locateincarcar2d);
	AddCmdExport(L, "peds", "locateAnyMeansCar3d", l_peds_locateanymeanscar3d);
	AddCmdExport(L, "peds", "locateOnFootCar3d", l_peds_locateonfootcar3d);
	AddCmdExport(L, "peds", "locateInCarCar3d", l_peds_locateincarcar3d);

	AddCmdExport(L, "game", "generateRandomFloatInRange", l_game_generaterandomfloatinrange);
	AddCmdExport(L, "vehicles", "lockDoors", l_vehicles_lockdoors);
	AddCmdExport(L, "vehicles", "explode", l_vehicles_explode);
	AddCmdExport(L, "fx", "addExplosion", l_fx_addexplosion);
	AddCmdExport(L, "peds", "turnToFace", l_peds_turntoface);
	AddCmdExport(L, "player", "turnCharToFace", l_player_turnchartoface);
	AddCmdExport(L, "player", "turnToFaceChar", l_player_turntofacechar);
	AddCmdExport(L, "peds", "setObjGotoCoordOnFoot", l_peds_setobjgotocoordonfoot);
	AddCmdExport(L, "fx", "setTaxiLights", l_fx_settaxilights);
	AddCmdExport(L, "world", "setGarage", l_world_setgarage);
	AddCmdExport(L, "vehicles", "setTargetForMissionGarage", l_vehicles_settargetformissiongarage);
	AddCmdExport(L, "vehicles", "isInMissionGarage", l_vehicles_isinmissiongarage);
	AddCmdExport(L, "vehicles", "applyBrakesToPlayers", l_vehicles_applybrakestoplayers);
	AddCmdExport(L, "player", "getHealth", l_player_gethealth);
	AddCmdExport(L, "peds", "switchRoads", l_peds_switchroads);
	AddCmdExport(L, "peds", "switchRoadsOff", l_peds_switchroadsoff);
	AddCmdExport(L, "peds", "lookAtAlways", l_peds_lookatalways);
	AddCmdExport(L, "player", "charLookAtAlways", l_player_charlookatalways);
	AddCmdExport(L, "player", "lookAtCharAlways", l_player_lookatcharalways);
	AddCmdExport(L, "peds", "stopLooking", l_peds_stoplooking);
	AddCmdExport(L, "player", "stopLooking", l_player_stoplooking);
	AddCmdExport(L, "peds", "setGangModels", l_peds_setgangmodels);
	AddCmdExport(L, "peds", "setGangCarModel", l_peds_setgangcarmodel);
	AddCmdExport(L, "peds", "setGangWeapons", l_peds_setgangweapons);
	AddCmdExport(L, "peds", "setObjRunToCoord", l_peds_setobjruntocoord);
	AddCmdExport(L, "script", "loadSpecialCharacter", l_script_loadspecialcharacter);
	AddCmdExport(L, "script", "hasSpecialCharacterLoaded", l_script_hasspecialcharacterloaded);
	AddCmdExport(L, "player", "isInRemoteMode", l_player_isinremotemode);
	AddCmdExport(L, "peds", "setPersonality", l_peds_setpersonality);
	AddCmdExport(L, "cutscene", "setOffset", l_cutscene_setoffset);
	AddCmdExport(L, "peds", "setAnimGroup", l_peds_setanimgroup);
	AddCmdExport(L, "script", "grabPhone", l_script_grabphone);
	AddCmdExport(L, "script", "turnPhoneOff", l_script_turnphoneoff);
	AddCmdExport(L, "fx", "drawCorona", l_fx_drawcorona);
	AddCmdExport(L, "fx", "drawLight", l_fx_drawlight);

	AddCmdExport(L, "peds", "setHeedThreats", l_peds_setheedthreats);
	AddCmdExport(L, "player", "setHeedThreats", l_player_setheedthreats);
	AddCmdExport(L, "script", "getControllerMode", l_script_getcontrollermode);
	AddCmdExport(L, "vehicles", "setCanRespray", l_vehicles_setcanrespray);
	AddCmdExport(L, "script", "unloadSpecialCharacter", l_script_unloadspecialcharacter);
	AddCmdExport(L, "player", "resetNumOfModelsKilled", l_player_resetnumofmodelskilled);
	AddCmdExport(L, "player", "getNumOfModelsKilled", l_player_getnumofmodelskilled);
	AddCmdExport(L, "objects", "createNoOffset", l_objects_createnooffset);
	AddCmdExport(L, "player", "isStopped", l_player_isstopped);
	AddCmdExport(L, "player", "setCharOnlyDamaged", l_player_setcharonlydamaged);
	AddCmdExport(L, "player", "setCarOnlyDamaged", l_player_setcaronlydamaged);
	AddCmdExport(L, "peds", "setProofs", l_peds_setproofs);
	AddCmdExport(L, "vehicles", "setProofs", l_vehicles_setproofs);

	AddCmdExport(L, "player", "isInAngledArea2d", l_player_isinangledarea2d);
	AddCmdExport(L, "player", "isInAngledAreaOnFoot2d", l_player_isinangledareaonfoot2d);
	AddCmdExport(L, "player", "isInAngledAreaInCar2d", l_player_isinangledareaincar2d);
	AddCmdExport(L, "player", "isStoppedInAngledArea2d", l_player_isstoppedinangledarea2d);
	AddCmdExport(L, "player", "isStoppedInAngledAreaOnFoot2d", l_player_isstoppedinangledareaonfoot2d);
	AddCmdExport(L, "player", "isStoppedInAngledAreaInCar2d", l_player_isstoppedinangledareaincar2d);
	AddCmdExport(L, "player", "isInAngledArea3d", l_player_isinangledarea3d);
	AddCmdExport(L, "player", "isInAngledAreaOnFoot3d", l_player_isinangledareaonfoot3d);
	AddCmdExport(L, "player", "isInAngledAreaInCar3d", l_player_isinangledareaincar3d);
	AddCmdExport(L, "player", "isStoppedInAngledArea3d", l_player_isstoppedinangledarea3d);
	AddCmdExport(L, "player", "isStoppedInAngledAreaOnFoot3d", l_player_isstoppedinangledareaonfoot3d);
	AddCmdExport(L, "player", "isStoppedInAngledAreaInCar3d", l_player_isstoppedinangledareaincar3d);

	AddCmdExport(L, "vehicles", "isInWater", l_vehicles_isinwater);
	AddCmdExport(L, "peds", "getClosestNode", l_peds_getclosestnode);
	AddCmdExport(L, "vehicles", "getClosestNode", l_vehicles_getclosestnode);
	AddCmdExport(L, "vehicles", "gotoCoordinatesAccurate", l_vehicles_gotocoordinatesaccurate);
	AddCmdExport(L, "vehicles", "isOnScreen", l_vehicles_isonscreen);
	AddCmdExport(L, "peds", "isOnScreen", l_peds_isonscreen);
	AddCmdExport(L, "objects", "isOnScreen", l_objects_isonscreen);
	AddCmdExport(L, "world", "getGroundZFor3dCoord", l_world_getgroundzfor3dcoord);
	AddCmdExport(L, "fx", "startScriptFire", l_fx_startscriptfire);
	AddCmdExport(L, "fx", "isScriptFireExtinguished", l_fx_isscriptfireextinguished);
	AddCmdExport(L, "fx", "removeScriptFire", l_fx_removescriptfire);
	AddCmdExport(L, "vehicles", "gotoCoords", l_vehicles_gotocoords);
	AddCmdExport(L, "vehicles", "stop", l_vehicles_stop);
	AddCmdExport(L, "player", "isShootingInArea", l_player_isshootinginarea);
	AddCmdExport(L, "peds", "isShootingInArea", l_peds_isshootinginarea);
	AddCmdExport(L, "player", "isCurrentWeapon", l_player_iscurrentweapon);
	AddCmdExport(L, "peds", "isCurrentWeapon", l_peds_iscurrentweapon);
	AddCmdExport(L, "vehicles", "setBoatCruiseSpeed", l_vehicles_setboatcruisespeed);
	AddCmdExport(L, "peds", "getRandomInZone", l_peds_getrandominzone);
	AddCmdExport(L, "player", "isInTaxi", l_player_isintaxi);
	AddCmdExport(L, "player", "isShooting", l_player_isshooting);
	AddCmdExport(L, "peds", "isShooting", l_peds_isshooting);
	AddCmdExport(L, "peds", "setAccuracy", l_peds_setaccuracy);
	AddCmdExport(L, "vehicles", "getSpeedMps", l_vehicles_getspeedmps);

	AddCmdExport(L, "cutscene", "load", l_cutscene_load);
	AddCmdExport(L, "objects", "createCutscene", l_objects_createcutscene);
	AddCmdExport(L, "cutscene", "setAnim", l_cutscene_setanim);
	AddCmdExport(L, "cutscene", "start", l_cutscene_start);
	AddCmdExport(L, "cutscene", "getTime", l_cutscene_gettime);
	AddCmdExport(L, "cutscene", "hasFinished", l_cutscene_hasfinished);
	AddCmdExport(L, "cutscene", "clear", l_cutscene_clear);
	AddCmdExport(L, "pickups", "createCollectable1", l_pickups_createcollectable1);
	AddCmdExport(L, "pickups", "setCollectable1Total", l_pickups_setcollectable1total);
	AddCmdExport(L, "peds", "isModel", l_peds_ismodel);
	AddCmdExport(L, "streaming", "loadSpecial", l_streaming_loadspecial);
	AddCmdExport(L, "cutscene", "createHead", l_cutscene_createhead);
	AddCmdExport(L, "cutscene", "setHeadAnim", l_cutscene_setheadanim);
	AddCmdExport(L, "vehicles", "getForwardX", l_vehicles_getforwardx);
	AddCmdExport(L, "vehicles", "getForwardY", l_vehicles_getforwardy);
	AddCmdExport(L, "world", "changeGarageType", l_world_changegaragetype);
	AddCmdExport(L, "messages", "printWith2NumbersNow", l_messages_printwith2numbersnow);

	AddCmdExport(L, "player", "madeProgress", l_player_madeprogress);
	AddCmdExport(L, "script", "setProgressTotal", l_script_setprogresstotal);
	AddCmdExport(L, "script", "registerJumpDistance", l_script_registerjumpdistance);
	AddCmdExport(L, "script", "registerJumpHeight", l_script_registerjumpheight);
	AddCmdExport(L, "script", "registerJumpFlips", l_script_registerjumpflips);
	AddCmdExport(L, "script", "registerJumpSpins", l_script_registerjumpspins);
	AddCmdExport(L, "script", "registerJumpStunt", l_script_registerjumpstunt);
	AddCmdExport(L, "script", "registerUniqueJumpFound", l_script_registeruniquejumpfound);
	AddCmdExport(L, "script", "setUniqueJumpsTotal", l_script_setuniquejumpstotal);
	AddCmdExport(L, "script", "registerPassengerDroppedOffTaxi", l_script_registerpassengerdroppedofftaxi);
	AddCmdExport(L, "stats", "registerMoneyMadeTaxi", l_stats_registermoneymadetaxi);
	AddCmdExport(L, "script", "registerMissionGiven", l_script_registermissiongiven);
	AddCmdExport(L, "script", "registerMissionPassed", l_script_registermissionpassed);
	AddCmdExport(L, "peds", "setRunning", l_peds_setrunning);
	AddCmdExport(L, "fx", "removeAllScriptFires", l_fx_removeallscriptfires);
	AddCmdExport(L, "peds", "hasBeenDamagedByWeapon", l_peds_hasbeendamagedbyweapon);
	AddCmdExport(L, "vehicles", "hasBeenDamagedByWeapon", l_vehicles_hasbeendamagedbyweapon);
}
