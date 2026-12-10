#include "common.h"

#include "Automobile.h"
#include "Camera.h"
#include "CarCtrl.h"
#include "CarGen.h"
#include "CivilianPed.h"
#include "CopPed.h"
#include "Cranes.h"
#include "DMAudio.h"
#include "EmergencyPed.h"
#include "Gangs.h"
#include "Garages.h"
#include "General.h"
#include "LuaCmdExports.h"
#include "LuaModels.h"
#include "LuaVM.h"
#include "Messages.h"
#include "ModelIndices.h"
#include "ModelRegistry.h"
#include "Object.h"
#include "Pad.h"
#include "Ped.h"
#include "PedRoutes.h"
#include "Placeable.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Population.h"
#include "Radar.h"
#include "Restart.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "Shadows.h"
#include "Text.h"
#include "Timer.h"
#include "User.h"
#include "Vehicle.h"
#include "Wanted.h"
#include "Weather.h"
#include "World.h"
#include "Zones.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Opcodes 300..499: the command bodies of that block, as methods on their
// modules.
//
// A converted script calls Cmd.NAME(...), which is the Lua wrapper in
// core/cmd/generated/, and that wrapper calls the method here:
// vehicles.createGenerator, peds.setObjWaitOnFoot, and so on. The opcode switch
// is gone; a command with no method here is one the port does not reach.
//
// Arguments are read in the command dictionary's order and type (the table in
// utils/opcodes: OP_INT is an integer, OP_FLOAT a number, OP_STRING a text key),
// and results are pushed in the order the command produced them, with the
// condition after them when the command asks a question. The result slot the
// byte code spelled as the first argument of the next command is not used here:
// the value is the answer.
//
// A handle that no longer names anything is a Lua error, which is what the
// body's script_assert said; the bodies that answered a gone handle instead
// (the cleanup commands) still answer it. A player slot is checked against
// NUMPLAYERS and a car generator against NUM_CARGENS: the byte code read those
// arrays with whatever number the script held, and a Lua call must not turn that
// into a write past them.

// --------------------------------------------------------------------- handles

// A negative handle is not an index and the pool would read behind its own
// flags for one, so it fails like an empty slot does.
static CPed *
PedOrNil(lua_State *L, int index)
{
	int32 handle = (int32)luaL_checkinteger(L, index);
	return handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
}

static CVehicle *
VehicleOrNil(lua_State *L, int index)
{
	int32 handle = (int32)luaL_checkinteger(L, index);
	return handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
}

static CObject *
ObjectOrNil(lua_State *L, int index)
{
	int32 handle = (int32)luaL_checkinteger(L, index);
	return handle >= 0 ? CPools::GetObjectPool()->GetAt(handle) : nil;
}

static CPed *
PedAt(lua_State *L, int index)
{
	CPed *ped = PedOrNil(L, index);
	if(ped == nil)
		luaL_error(L, "peds: ped handle %d is gone", (int32)luaL_checkinteger(L, index));
	return ped;
}

static CVehicle *
VehicleAt(lua_State *L, int index)
{
	CVehicle *vehicle = VehicleOrNil(L, index);
	if(vehicle == nil)
		luaL_error(L, "vehicles: vehicle handle %d is gone", (int32)luaL_checkinteger(L, index));
	return vehicle;
}

static CObject *
ObjectAt(lua_State *L, int index)
{
	CObject *object = ObjectOrNil(L, index);
	if(object == nil)
		luaL_error(L, "objects: object handle %d is gone", (int32)luaL_checkinteger(L, index));
	return object;
}

static CPlayerInfo *
PlayerAt(lua_State *L, int index)
{
	int32 slot = (int32)luaL_checkinteger(L, index);
	if(slot < 0 || slot >= NUMPLAYERS)
		luaL_error(L, "player: %d is not a player slot", slot);
	return &CWorld::Players[slot];
}

static CPlayerPed *
PlayerPedAt(lua_State *L, int index)
{
	CPlayerPed *ped = PlayerAt(L, index)->m_pPed;
	if(ped == nil)
		luaL_error(L, "player: player %d has no ped", (int32)luaL_checkinteger(L, index));
	return ped;
}

// The eight characters the script space held as a text key, copied the way
// CTheScripts::ReadTextLabelFromScript copied it out of the command that was
// being run.
static void
ReadKey(lua_State *L, int index, char *buf)
{
	strncpy(buf, luaL_checkstring(L, index), KEY_LENGTH_IN_SCRIPT - 1);
	buf[KEY_LENGTH_IN_SCRIPT - 1] = '\0';
}

static wchar *
KeyText(lua_State *L, int index)
{
	return TheText.Get(luaL_checkstring(L, index));
}

// The id an area test draws its ground indicator under: the command itself, so
// two area tests of one thread get two markers.
static uintptr
CmdOwner(lua_State *L)
{
	return ScriptCommandId(L);
}

// A point on the ground when its z says "the ground here": MAP_Z_LOW_LIMIT is
// -100.0f in src/core/World.h and every body tested for it.
static CVector
GroundPoint(float x, float y, float z)
{
	CVector pos;
	pos.x = x;
	pos.y = y;
	pos.z = z;
	if(pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	return pos;
}

// The heading in the degrees a script writes down: radians turned back, and
// wrapped into 0..360 the way every heading body did it.
static float
HeadingDegrees(CEntity *entity)
{
	float angle = RADTODEG(entity->GetForward().Heading());
	if(angle < 0.0f)
		angle += 360.0f;
	if(angle > 360.0f)
		angle -= 360.0f;
	return angle;
}

// A character's heading is the car's while he sits in one.
static float
PedHeadingDegrees(CPed *ped)
{
	CEntity *heading = ped->bInVehicle && ped->m_pMyVehicle ? (CEntity*)ped->m_pMyVehicle
	                                                        : (CEntity*)ped;
	return HeadingDegrees(heading);
}

// SET_CHAR_HEADING and SET_PLAYER_HEADING: a character in a car does not turn
// (the car does), and both rotation fields are set so the turn is not animated
// from the old one.
static void
SetPedHeading(CPed *ped, float degrees)
{
	if(ped->bInVehicle)
		return;
	ped->m_fRotationCur = DEGTORAD(degrees);
	ped->m_fRotationDest = ped->m_fRotationCur;
	ped->SetHeading(DEGTORAD(degrees));
}

// TURN_CHAR_TO_FACE_COORD: the heading towards the point, from the car's own
// place while he is in one. A character in a car does not turn.
static void
TurnPedToFace(CPed *ped, float x, float y)
{
	CVehicle *vehicle = ped->bInVehicle ? ped->m_pMyVehicle : nil;
	CVector pos = vehicle ? vehicle->GetPosition() : ped->GetPosition();
	float heading = CGeneral::GetATanOfXY(pos.x - x, pos.y - y);
	heading += HALFPI;
	if(heading > TWOPI)
		heading -= TWOPI;
	if(vehicle == nil){
		ped->m_fRotationCur = heading;
		ped->m_fRotationDest = heading;
		ped->SetHeading(heading);
	}
}

// What an "on foot" or "in a car" area test asks besides the box.
enum eAreaKind
{
	AREA_ANY,
	AREA_ON_FOOT,
	AREA_IN_CAR
};

// IS_*_IN_AREA and IS_*_STOPPED_IN_AREA: the box with its corners in either
// order (CPlaceable::IsWithinArea sorts them, as the bodies did), the subject's
// own position or its car's, and the ground indicator the last argument asks
// for. A subject that has to be stopped and is not answers false without looking
// at the box, which is what the bodies did.
static bool
AreaBox(lua_State *L, int first, bool b3D, CPlaceable *place, bool wantStopped,
        bool subjectStopped, bool inCar, eAreaKind kind)
{
	float x1 = (float)luaL_checknumber(L, first);
	float y1 = (float)luaL_checknumber(L, first + 1);
	int at = first + 2;
	float z1 = 0.0f;
	if(b3D)
		z1 = (float)luaL_checknumber(L, at++);
	float x2 = (float)luaL_checknumber(L, at++);
	float y2 = (float)luaL_checknumber(L, at++);
	float z2 = 0.0f;
	if(b3D)
		z2 = (float)luaL_checknumber(L, at++);
	bool debug = luaL_checkinteger(L, at) != 0;

	bool inside = false;
	if(!wantStopped || subjectStopped)
		inside = b3D ? place->IsWithinArea(x1, y1, z1, x2, y2, z2)
		             : place->IsWithinArea(x1, y1, x2, y2);
	if(debug)
		CTheScripts::HighlightImportantArea((uint32)CmdOwner(L), x1, y1, x2, y2,
		                                    b3D ? (z1 + z2) / 2 : MAP_Z_LOW_LIMIT);
	if(CTheScripts::DbgFlag){
		if(b3D)
			CTheScripts::DrawDebugCube(x1, y1, z1, x2, y2, z2);
		else
			CTheScripts::DrawDebugSquare(x1, y1, x2, y2);
	}

	if(!inside)
		return false;
	switch(kind){
	case AREA_ON_FOOT: return !inCar;
	case AREA_IN_CAR: return inCar;
	default: return true;
	}
}

// The box a LOCATE_*_POINT_* opcode describes: the centre, the half extents and
// the debug flag after them. The z pair is left out of the 2D form, the way the
// byte code laid it out.
static void
ReadAroundBox(lua_State *L, int first, bool b3D, CVector *centre,
              float *dX, float *dY, float *dZ, bool *debug)
{
	centre->x = (float)luaL_checknumber(L, first);
	centre->y = (float)luaL_checknumber(L, first + 1);
	centre->z = 0.0f;
	*dZ = 0.0f;
	int at = first + 2;
	if(b3D)
		centre->z = (float)luaL_checknumber(L, at++);
	*dX = (float)luaL_checknumber(L, at++);
	*dY = (float)luaL_checknumber(L, at++);
	if(b3D)
		*dZ = (float)luaL_checknumber(L, at++);
	*debug = luaL_checkinteger(L, at) != 0;
}

static void
AroundBoxDraw(lua_State *L, CVector centre, float dX, float dY, float dZ, bool b3D, bool debug)
{
	if(debug)
		CTheScripts::HighlightImportantArea((uint32)CmdOwner(L),
			centre.x - dX, centre.y - dY, centre.x + dX, centre.y + dY,
			b3D ? centre.z : MAP_Z_LOW_LIMIT);
	if(CTheScripts::DbgFlag){
		if(b3D)
			CTheScripts::DrawDebugCube(centre.x - dX, centre.y - dY, centre.z - dZ,
			                           centre.x + dX, centre.y + dY, centre.z + dZ);
		else
			CTheScripts::DrawDebugSquare(centre.x - dX, centre.y - dY,
			                             centre.x + dX, centre.y + dY);
	}
}

// SET_CHAR_INVINCIBLE and SET_PLAYER_INVINCIBLE: what makes a character take
// no damage. The build has no single invincibility flag on a character, so this
// is the set CPlayerInfo::MakePlayerSafe turns on when it makes the player
// invincible: the five proof bits, and the player's own "can be damaged" flag,
// which is the only invincibility the engine reads back.
static void
SetInvincible(CPed *ped, bool on)
{
	ped->bBulletProof = on;
	ped->bFireProof = on;
	ped->bCollisionProof = on;
	ped->bMeleeProof = on;
	ped->bExplosionProof = on;
	if(ped->IsPlayer())
		((CPlayerPed*)ped)->m_bCanBeDamaged = !on;
}

// ---------------------------------------------------------------- 300..399

// 300 SET_CHAR_INVINCIBLE
static int
l_peds_setinvincible(lua_State *L)
{
	SetInvincible(PedAt(L, 1), luaL_checkinteger(L, 2) != 0);
	return 0;
}

// 301 SET_PLAYER_INVINCIBLE
static int
l_player_setinvincible(lua_State *L)
{
	SetInvincible(PlayerPedAt(L, 1), luaL_checkinteger(L, 2) != 0);
	return 0;
}

// 302 SET_CHAR_GRAPHIC_TYPE: nothing in the build keeps a "graphic type" for a
// character - no model, visibility or draw flag reads one - so the command is
// taken and changes nothing.
static int
l_peds_setgraphictype(lua_State *L)
{
	(void)L;
	return 0;
}

// 303 SET_PLAYER_GRAPHIC_TYPE
static int
l_player_setgraphictype(lua_State *L)
{
	(void)L;
	return 0;
}

// 304 HAS_PLAYER_BEEN_ARRESTED: whether the player is in the arrested state.
static int
l_player_hasbeenarrested(lua_State *L)
{
	lua_pushboolean(L, PlayerAt(L, 1)->m_WBState == WBSTATE_BUSTED);
	return 1;
}

// 305 STOP_CHAR_DRIVING: the character keeps his driving objective and his car
// - no engine call stops a driving character short - so the command is taken
// and changes nothing.
static int
l_peds_stopdriving(lua_State *L)
{
	(void)L;
	return 0;
}

// 306 KILL_CHAR: the character dies the way the AI kills one, with the default
// knock-down animation. A player who cannot be damaged is left alive, which is
// CPed::SetDie's own check.
static int
l_peds_kill(lua_State *L)
{
	PedAt(L, 1)->SetDie();
	return 0;
}

// 307 SET_FAVOURITE_CAR_MODEL_FOR_CHAR: the build keeps no favourite car for a
// character (that is not what the traffic code reads), so nothing is set.
static int
l_peds_setfavouritecarmodel(lua_State *L)
{
	(void)L;
	return 0;
}

// 308 SET_CHAR_OCCUPATION: a character's occupation in this build is his model
// and ped type, which this command does not change, so nothing is set.
static int
l_peds_setoccupation(lua_State *L)
{
	(void)L;
	return 0;
}

// 309 CHANGE_CAR_LOCK: the lock state, as the byte code stored it.
static int
l_vehicles_changelock(lua_State *L)
{
	VehicleAt(L, 1)->m_nDoorLock = (eCarLock)luaL_checkinteger(L, 2);
	return 0;
}

// 310 SHAKE_CAM_WITH_POINT: the first argument is the force in thousandths,
// around the point the other three name.
static int
l_camera_shakewithpoint(lua_State *L)
{
	float force = (float)luaL_checkinteger(L, 1) / 1000.0f;
	float x = (float)luaL_checknumber(L, 2);
	float y = (float)luaL_checknumber(L, 3);
	float z = (float)luaL_checknumber(L, 4);
	TheCamera.CamShake(force, x, y, z);
	return 0;
}

// 311 IS_CAR_MODEL: the car's model index against the id the script named. The
// id is not turned into an engine model, the way the body did not.
static int
l_vehicles_ismodel(lua_State *L)
{
	CVehicle *car = VehicleAt(L, 1);
	lua_pushboolean(L, car->GetModelIndex() == (int32)luaL_checkinteger(L, 2));
	return 1;
}

// 312 IS_CAR_REMAP: the build keeps no remap level on a car - nothing reads or
// writes one - so no car is remapped and the answer is no.
static int
l_vehicles_isremap(lua_State *L)
{
		lua_pushboolean(L, false);
	return 1;
}

// 313 HAS_CAR_JUST_SUNK: a car has sunk once it is drowning its occupants in
// water, which is the only state the engine keeps for it.
static int
l_vehicles_hasjustsunk(lua_State *L)
{
	lua_pushboolean(L, VehicleAt(L, 1)->bIsDrowning);
	return 1;
}

// 314 SET_CAR_NO_COLLIDE: the car's collision is off while the flag is set.
static int
l_vehicles_setnocollide(lua_State *L)
{
	VehicleAt(L, 1)->bUsesCollision = luaL_checkinteger(L, 2) == 0;
	return 0;
}

// 315 IS_CAR_DEAD_IN_AREA_2D: wrecked, then inside the box. The corners may come
// either way round, CPlaceable::IsWithinArea sorts them; the highlight and the
// debug square are the byte code's own.
static int
l_vehicles_isdeadinarea2d(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	float x1 = (float)luaL_checknumber(L, 2);
	float y1 = (float)luaL_checknumber(L, 3);
	float x2 = (float)luaL_checknumber(L, 4);
	float y2 = (float)luaL_checknumber(L, 5);
	bool debug = luaL_checkinteger(L, 6) != 0;

	bool dead = vehicle->GetStatus() == STATUS_WRECKED &&
	            vehicle->IsWithinArea(x1, y1, x2, y2);
	if(debug)
		CTheScripts::HighlightImportantArea((uint32)CmdOwner(L), x1, y1, x2, y2, MAP_Z_LOW_LIMIT);
	if(CTheScripts::DbgFlag)
		CTheScripts::DrawDebugSquare(x1, y1, x2, y2);
	lua_pushboolean(L, dead);
	return 1;
}

// 316 IS_CAR_DEAD_IN_AREA_3D
static int
l_vehicles_isdeadinarea3d(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	float x1 = (float)luaL_checknumber(L, 2);
	float y1 = (float)luaL_checknumber(L, 3);
	float z1 = (float)luaL_checknumber(L, 4);
	float x2 = (float)luaL_checknumber(L, 5);
	float y2 = (float)luaL_checknumber(L, 6);
	float z2 = (float)luaL_checknumber(L, 7);
	bool debug = luaL_checkinteger(L, 8) != 0;

	bool dead = vehicle->GetStatus() == STATUS_WRECKED &&
	            vehicle->IsWithinArea(x1, y1, z1, x2, y2, z2);
	if(debug)
		CTheScripts::HighlightImportantArea((uint32)CmdOwner(L), x1, y1, x2, y2, (z1 + z2) / 2);
	if(CTheScripts::DbgFlag)
		CTheScripts::DrawDebugCube(x1, y1, z1, x2, y2, z2);
	lua_pushboolean(L, dead);
	return 1;
}

// 317 IS_TRAILER_ATTACHED: this engine has no trailers - no car keeps one, no
// command hooks one up - so nothing is attached and the answer is no.
static int
l_fx_istrailerattached(lua_State *L)
{
		lua_pushboolean(L, false);
	return 1;
}

// 318 IS_CAR_ON_TRAILER: as above, no car is on a trailer.
static int
l_vehicles_isontrailer(lua_State *L)
{
		lua_pushboolean(L, false);
	return 1;
}

// 319 HAS_CAR_GOT_WEAPON: no car carries a weapon in this build (nothing keeps
// one, and the guns a model has are the model's), so the answer is no.
static int
l_vehicles_hasgotweapon(lua_State *L)
{
		lua_pushboolean(L, false);
	return 1;
}

// 320 PARK: there is no parking manoeuvre for it to start - the car park flag
// belongs to CREATE_RANDOM_CAR_FOR_CAR_PARK, another command - so nothing is
// parked and HAS_PARK_FINISHED (321) answers no.
static int
l_script_park(lua_State *L)
{
	(void)L;
	return 0;
}

// 321 HAS_PARK_FINISHED
static int
l_script_hasparkfinished(lua_State *L)
{
		lua_pushboolean(L, false);
	return 1;
}

// 322 KILL_ALL_PASSENGERS: every character riding in the car dies, the driver
// excepted, which is the seat list's own idea of a passenger. An empty seat is
// skipped.
static int
l_script_killallpassengers(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	for(int i = 0; i < vehicle->m_nNumPassengers; i++)
		if(vehicle->pPassengers[i])
			vehicle->pPassengers[i]->SetDie();
	return 0;
}

// 323 SET_CAR_BULLETPROOF
static int
l_vehicles_setbulletproof(lua_State *L)
{
	VehicleAt(L, 1)->bBulletProof = luaL_checkinteger(L, 2) != 0;
	return 0;
}

// 324 SET_CAR_FLAMEPROOF
static int
l_vehicles_setflameproof(lua_State *L)
{
	VehicleAt(L, 1)->bFireProof = luaL_checkinteger(L, 2) != 0;
	return 0;
}

// 325 SET_CAR_ROCKETPROOF: blasts of any kind, which is the explosion proof bit.
static int
l_vehicles_setrocketproof(lua_State *L)
{
	VehicleAt(L, 1)->bExplosionProof = luaL_checkinteger(L, 2) != 0;
	return 0;
}

// 326 IS_CARBOMB_ACTIVE: a bomb is fitted, whatever kind it is - the same test
// IS_CAR_ARMED_WITH_ANY_BOMB makes.
static int
l_script_iscarbombactive(lua_State *L)
{
	lua_pushboolean(L, VehicleAt(L, 1)->m_bombType != CARBOMB_NONE);
	return 1;
}

// 327 GIVE_CAR_ALARM: the alarm sounds for fifteen seconds, the number the
// break-in path sets when a car with an armed alarm is opened.
static int
l_vehicles_givealarm(lua_State *L)
{
	VehicleAt(L, 1)->m_nAlarmState = 15000;
	return 0;
}

// 328 PUT_CAR_ON_TRAILER: there are no trailers to put a car on, so nothing
// moves.
static int
l_vehicles_putontrailer(lua_State *L)
{
	(void)L;
	return 0;
}

// 329 IS_CAR_CRUSHED: whether the crusher has finished with this car. The body
// asked the garages by index, not by handle.
static int
l_vehicles_iscrushed(lua_State *L)
{
	lua_pushboolean(L, CGarages::HasCarBeenCrushed((int32)luaL_checkinteger(L, 1)));
	return 1;
}

// 330 CREATE_GANG_CAR is not here: the command names a gang and a place but not
// the model it should spawn, and nothing in the build maps a gang to a car the
// way the command would need.

// 331 CREATE_CAR_GENERATOR: the generator put down, its index answered. A z
// above the map floor is lifted by the same 0.015 the body added. The model is
// its name (scripts/core/cmd.lua translates the converted script's number), and
// no name at all is the byte code's -1: a generator that makes any car the zone
// calls for.
static int
l_vehicles_creategenerator(lua_State *L)
{
	CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
	            (float)luaL_checknumber(L, 3));
	if(pos.z > MAP_Z_LOW_LIMIT)
		pos.z += 0.015f;
	float angle = (float)luaL_checknumber(L, 4);
	int32 model = lua_isnoneornil(L, 5) ? -1 : LuaModelSlot(L, 5, "vehicles.createGenerator");
	int32 p[7];
	for(int i = 0; i < 7; i++)
		p[i] = (int32)luaL_checkinteger(L, 6 + i);
	int32 generator = CTheCarGenerators::CreateCarGenerator(pos.x, pos.y, pos.z, angle,
		model, (int16)p[0], (int16)p[1], (uint8)p[2],
		(uint8)p[3], (uint8)p[4], (uint16)p[5], (uint16)p[6]);
	lua_pushinteger(L, generator);
	return 1;
}

// 332 SWITCH_CAR_GENERATOR: off for zero, a number of cars left for 1..100,
// unlimited above that.
static int
l_vehicles_switchgenerator(lua_State *L)
{
	int32 index = (int32)luaL_checkinteger(L, 1);
	int32 uses = (int32)luaL_checkinteger(L, 2);
	if(index < 0 || index >= NUM_CARGENS)
		return luaL_error(L, "vehicles.switchGenerator: %d is not a car generator", index);
	CCarGenerator *generator = &CTheCarGenerators::CarGeneratorArray[index];
	if(uses == 0)
		generator->SwitchOff();
	else if(uses <= 100){
		generator->SwitchOn();
		generator->SetUsesRemaining((uint16)uses);
	}else
		generator->SwitchOn();
	return 0;
}

// 333 ADD_PAGER_MESSAGE: the text key and the three numbers the pager shows
// with it - the page, the part and how long it stays. The opcode table lists no
// arguments for this one, but the body in the byte code read these four, and a
// key is what makes a pager message.
static int
l_messages_addpager(lua_State *L)
{
	wchar *text = KeyText(L, 1);
	uint16 page = (uint16)luaL_checkinteger(L, 2);
	uint16 part = (uint16)luaL_checkinteger(L, 3);
	uint16 time = (uint16)luaL_checkinteger(L, 4);
	CUserDisplay::Pager.AddMessage(text, page, part, time);
	return 0;
}

// 334 DISPLAY_ONSCREEN_TIMER: the clock in a variable slot, counting down when
// the second argument is set. The clock owns its number now (the variable space
// the offset pointed into is Lua's), so a call may hand the value to start from
// as a third argument; the command bodies in scripts/core/cmd/game.lua take it
// from the script's variable. The body's non-direct branch read the slot number
// as the flag; a Lua call is the direct one.
static int
l_game_displayonscreentimer(lua_State *L)
{
	int32 id = (int32)luaL_checkinteger(L, 1);
	bool countDown = luaL_checkinteger(L, 2) != 0;
	int32 value = (int32)luaL_optinteger(L, 3, 0);
	CUserDisplay::OnscnTimer.AddClock(id, value, nil, countDown);
	return 0;
}

// 335 CLEAR_ONSCREEN_TIMER
static int
l_game_clearonscreentimer(lua_State *L)
{
	CUserDisplay::OnscnTimer.ClearClock((int32)luaL_checkinteger(L, 1));
	return 0;
}

// 336 DISPLAY_ONSCREEN_COUNTER: a counter in a variable slot, with the display
// type the second argument names and, as a third argument, the number to show.
static int
l_script_displayonscreencounter(lua_State *L)
{
	int32 id = (int32)luaL_checkinteger(L, 1);
	uint16 type = (uint16)luaL_checkinteger(L, 2);
	int32 value = (int32)luaL_optinteger(L, 3, 0);
	CUserDisplay::OnscnTimer.AddCounter(id, value, type, nil, 0);
	return 0;
}

// 337 CLEAR_ONSCREEN_COUNTER
static int
l_script_clearonscreencounter(lua_State *L)
{
	CUserDisplay::OnscnTimer.ClearCounter((int32)luaL_checkinteger(L, 1));
	return 0;
}

// 338 SET_ZONE_CAR_INFO: the zone's day car density, cop threshold and the nine
// gang densities, for every info zone with that label.
static int
l_vehicles_setzoneinfo(lua_State *L)
{
	char label[12];
	ReadKey(L, 1, label);
	int32 p[12];
	for(int i = 0; i < 12; i++)
		p[i] = (int32)luaL_checkinteger(L, 2 + i);
	int16 gangDensities[NUM_GANGS] = { 0 };
	for(int i = 0; i < NUM_GANGS; i++)
		gangDensities[i] = (int16)p[i + 2];

	int32 zone = CTheZones::FindZoneByLabelAndReturnIndex(label, ZONE_INFO);
	for(int i = 0; i < NUM_GANGS; i++)
		if(gangDensities[i] != 0 && CGangs::GetGangInfo(i)->m_nVehicleMI == -1)
			debug("SET_ZONE_CAR_INFO - Gang %d car ratio should be 0 in %s zone\n", i + 1, label);
	if(zone < 0){
		debug("Couldn't find zone - %s\n", label);
		return 0;
	}
	while(zone >= 0){
		CTheZones::SetZoneCarInfo(zone, (uint8)p[0], (int16)p[1], (int16)p[11],
		                          gangDensities);
		zone = CTheZones::FindNextZoneByLabelAndReturnIndex(label, ZONE_INFO);
	}
	return 0;
}

// 339 IS_CHAR_IN_GANG_ZONE: nothing in the build marks a gang zone (Vice City
// has no gang territory), so no character is ever in one.
static int
l_peds_isingangzone(lua_State *L)
{
		lua_pushboolean(L, false);
	return 1;
}

// 340 IS_CHAR_IN_ZONE: whether the character's place, or the car's while he is
// in one, is inside the navigation zone the label names.
static int
l_peds_isinzone(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	char label[12];
	ReadKey(L, 2, label);
	int16 zone = CTheZones::FindZoneByLabelAndReturnIndex(label, ZONE_DEFAULT);
	CVector pos = ped->bInVehicle ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
	lua_pushboolean(L, CTheZones::PointLiesWithinZone(&pos,
		CTheZones::GetNavigationZone(zone)));
	return 1;
}

// 341 SET_CAR_DENSITY: the zone's car density for day or night, for every info
// zone with that label, the way SET_ZONE_CAR_INFO walks them.
static int
l_vehicles_setdensity(lua_State *L)
{
	char label[12];
	ReadKey(L, 1, label);
	uint8 day = (uint8)(luaL_checkinteger(L, 2) != 0);
	uint16 density = (uint16)luaL_checkinteger(L, 3);

	int32 zone = CTheZones::FindZoneByLabelAndReturnIndex(label, ZONE_INFO);
	if(zone < 0){
		debug("SET_CAR_DENSITY - Couldn't find zone - %s\n", label);
		return 0;
	}
	while(zone >= 0){
		CTheZones::SetCarDensity((uint16)zone, day, density);
		zone = CTheZones::FindNextZoneByLabelAndReturnIndex(label, ZONE_INFO);
	}
	return 0;
}

// 342 SET_PED_DENSITY: the same for the zone's pedestrians.
static int
l_peds_setdensity(lua_State *L)
{
	char label[12];
	ReadKey(L, 1, label);
	uint8 day = (uint8)(luaL_checkinteger(L, 2) != 0);
	uint16 density = (uint16)luaL_checkinteger(L, 3);

	int32 zone = CTheZones::FindZoneByLabelAndReturnIndex(label, ZONE_INFO);
	if(zone < 0){
		debug("SET_PED_DENSITY - Couldn't find zone - %s\n", label);
		return 0;
	}
	while(zone >= 0){
		CTheZones::SetPedDensity((uint16)zone, day, density);
		zone = CTheZones::FindNextZoneByLabelAndReturnIndex(label, ZONE_INFO);
	}
	return 0;
}

// 343 POINT_CAMERA_AT_PLAYER: the camera on the player. The first argument is
// the player slot the body did not read.
static int
l_player_pointcamera(lua_State *L)
{
	luaL_checkinteger(L, 1);
	TheCamera.TakeControl(nil, (int16)luaL_checkinteger(L, 2),
	                      (int16)luaL_checkinteger(L, 3), CAMCONTROL_SCRIPT);
	return 0;
}

// 344 POINT_CAMERA_AT_CAR: a car that is gone leaves the camera alone, as the
// body did.
static int
l_vehicles_pointcamera(lua_State *L)
{
	CVehicle *vehicle = VehicleOrNil(L, 1);
	if(vehicle)
		TheCamera.TakeControl(vehicle, (int16)luaL_checkinteger(L, 2),
		                      (int16)luaL_checkinteger(L, 3), CAMCONTROL_SCRIPT);
	return 0;
}

// 345 POINT_CAMERA_AT_CHAR
static int
l_peds_pointcamera(lua_State *L)
{
	CPed *ped = PedOrNil(L, 1);
	if(ped)
		TheCamera.TakeControl(ped, (int16)luaL_checkinteger(L, 2),
		                      (int16)luaL_checkinteger(L, 3), CAMCONTROL_SCRIPT);
	return 0;
}

// 346 RESTORE_CAMERA: the plain restore, not a jump cut.
static int
l_camera_restore(lua_State *L)
{
	(void)L;
	TheCamera.Restore();
	return 0;
}

// 347 SHAKE_PAD: the pad shakes for the given time in milliseconds at the given
// frequency out of 255. There is one pad per player, and the body indexed the
// array with whatever number the script held while it wrote to the pad, so a
// number outside the players is an error rather than a write past it.
static int
l_input_shakepad(lua_State *L)
{
	int32 pad = (int32)luaL_checkinteger(L, 1);
	if(pad < 0 || pad >= NUMPLAYERS)
		return luaL_error(L, "input.shakePad: %d is not a pad", pad);
	CPad::GetPad(pad)->StartShake((int16)luaL_checkinteger(L, 2),
	                              (uint8)luaL_checkinteger(L, 3));
	return 0;
}

// 348 SET_ZONE_PED_INFO: the zone's day ped density, the nine gang densities
// and the cop threshold, for every info zone with that label.
static int
l_peds_setzoneinfo(lua_State *L)
{
	char label[12];
	ReadKey(L, 1, label);
	int32 p[12];
	for(int i = 0; i < 12; i++)
		p[i] = (int32)luaL_checkinteger(L, 2 + i);

	int16 zone = CTheZones::FindZoneByLabelAndReturnIndex(label, ZONE_INFO);
	if(zone < 0){
		debug("Couldn't find zone - %s\n", label);
		return 0;
	}
	while(zone >= 0){
		CTheZones::SetZonePedInfo(zone, (uint8)p[0], (int16)p[1], (int16)p[2],
			(int16)p[3], (int16)p[4], (int16)p[5], (int16)p[6], (int16)p[7],
			(int16)p[8], (int16)p[9], (int16)p[10], (int16)p[11]);
		zone = CTheZones::FindNextZoneByLabelAndReturnIndex(label, ZONE_INFO);
	}
	return 0;
}

// 349 SET_TIME_SCALE
static int
l_script_settimescale(lua_State *L)
{
	CTimer::SetTimeScale((float)luaL_checknumber(L, 1));
	return 0;
}

// 350 IS_CAR_IN_AIR: no wheel of the car on the ground, asked of the car itself
// (CAutomobile::GetAllWheelsOffGround), the way IS_CAR_IN_AIR_PROPER is.
static int
l_vehicles_isinair(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	if(!vehicle->IsCar())
		return luaL_error(L, "vehicles.isInAir: %d is not a car",
		                  (int32)luaL_checkinteger(L, 1));
	lua_pushboolean(L, ((CAutomobile*)vehicle)->GetAllWheelsOffGround());
	return 1;
}

// 351 SET_FIXED_CAMERA_POSITION: where the fixed camera is, and which way is up.
static int
l_camera_setfixedposition(lua_State *L)
{
	CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
	            (float)luaL_checknumber(L, 3));
	CVector up((float)luaL_checknumber(L, 4), (float)luaL_checknumber(L, 5),
	           (float)luaL_checknumber(L, 6));
	TheCamera.SetCamPositionForFixedMode(pos, up);
	return 0;
}

// 352 POINT_CAMERA_AT_POINT: the camera looking at a point, with the style the
// fourth argument names.
static int
l_camera_pointatpoint(lua_State *L)
{
	CVector pos = GroundPoint((float)luaL_checknumber(L, 1),
	                          (float)luaL_checknumber(L, 2),
	                          (float)luaL_checknumber(L, 3));
	TheCamera.TakeControlNoEntity(pos, (int16)luaL_checkinteger(L, 4), CAMCONTROL_SCRIPT);
	return 0;
}

// 353 ADD_BLIP_FOR_CAR_OLD: the car, the sprite slot the engine ignores, the
// display. The unique handle is answered, as the result slot held it.
static int
l_radar_addforcarold(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	int32 colour = (int32)luaL_checkinteger(L, 2);
	int32 display = (int32)luaL_checkinteger(L, 3);
	lua_pushinteger(L, CRadar::SetEntityBlip(BLIP_CAR, CPools::GetVehiclePool()->GetIndex(vehicle),
	                                         colour, (eBlipDisplay)display));
	return 1;
}

// 354 ADD_BLIP_FOR_CHAR_OLD
static int
l_radar_addforcharold(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	int32 colour = (int32)luaL_checkinteger(L, 2);
	int32 display = (int32)luaL_checkinteger(L, 3);
	lua_pushinteger(L, CRadar::SetEntityBlip(BLIP_CHAR, CPools::GetPedPool()->GetIndex(ped),
	                                         colour, (eBlipDisplay)display));
	return 1;
}

// 355 ADD_BLIP_FOR_OBJECT_OLD: the object, the sprite slot the engine ignores
// and the display; the unique handle is the answer, as the result slot held it.
static int
l_radar_addforobjectold(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	int32 colour = (int32)luaL_checkinteger(L, 2);
	int32 display = (int32)luaL_checkinteger(L, 3);
	lua_pushinteger(L, CRadar::SetEntityBlip(BLIP_OBJECT, CPools::GetObjectPool()->GetIndex(object),
	                                         colour, (eBlipDisplay)display));
	return 1;
}

// 357 CHANGE_BLIP_COLOUR
static int
l_radar_changecolour(lua_State *L)
{
	CRadar::ChangeBlipColour((int32)luaL_checkinteger(L, 1),
	                         (int32)luaL_checkinteger(L, 2));
	return 0;
}

// 358 DIM_BLIP: darker when the second argument is one, normal otherwise.
static int
l_radar_dim(lua_State *L)
{
	CRadar::ChangeBlipBrightness((int32)luaL_checkinteger(L, 1),
	                             (int32)luaL_checkinteger(L, 2));
	return 0;
}

// 359 ADD_BLIP_FOR_COORD_OLD: a coordinate blip, a z at or below the map floor
// meaning the ground here.
static int
l_radar_addforcoordold(lua_State *L)
{
	CVector pos = GroundPoint((float)luaL_checknumber(L, 1),
	                          (float)luaL_checknumber(L, 2),
	                          (float)luaL_checknumber(L, 3));
	int32 colour = (int32)luaL_checkinteger(L, 4);
	int32 display = (int32)luaL_checkinteger(L, 5);
	lua_pushinteger(L, CRadar::SetCoordBlip(BLIP_COORD, pos, colour, (eBlipDisplay)display));
	return 1;
}

// 360 CHANGE_BLIP_SCALE
static int
l_radar_changescale(lua_State *L)
{
	CRadar::ChangeBlipScale((int32)luaL_checkinteger(L, 1),
	                        (int32)luaL_checkinteger(L, 2));
	return 0;
}

// 361 SET_FADING_COLOUR: the three colour components of the fade.
static int
l_script_setfadingcolour(lua_State *L)
{
	TheCamera.SetFadeColour((uint8)luaL_checkinteger(L, 1),
	                        (uint8)luaL_checkinteger(L, 2),
	                        (uint8)luaL_checkinteger(L, 3));
	return 0;
}

// 362 DO_FADE: the milliseconds the script gave, and 0 fades out, 1 fades in.
static int
l_cutscene_dofade(lua_State *L)
{
	float ms = (float)luaL_checkinteger(L, 1);
	bool fadeIn = luaL_checkinteger(L, 2) != 0;
	TheCamera.Fade(ms / 1000.0f, fadeIn);
	return 0;
}

// 363 GET_FADING_STATUS: whether a fade is still running.
static int
l_stats_getfadingstatus(lua_State *L)
{
	(void)L;
	lua_pushboolean(L, TheCamera.GetFading());
	return 1;
}

// 364 ADD_HOSPITAL_RESTART
static int
l_script_addhospitalrestart(lua_State *L)
{
	CVector pos = GroundPoint((float)luaL_checknumber(L, 1),
	                          (float)luaL_checknumber(L, 2),
	                          (float)luaL_checknumber(L, 3));
	CRestart::AddHospitalRestartPoint(pos, (float)luaL_checknumber(L, 4));
	return 0;
}

// 365 ADD_POLICE_RESTART
static int
l_script_addpolicerestart(lua_State *L)
{
	CVector pos = GroundPoint((float)luaL_checknumber(L, 1),
	                          (float)luaL_checknumber(L, 2),
	                          (float)luaL_checknumber(L, 3));
	CRestart::AddPoliceRestartPoint(pos, (float)luaL_checknumber(L, 4));
	return 0;
}

// 366 OVERRIDE_NEXT_RESTART
static int
l_script_overridenextrestart(lua_State *L)
{
	CVector pos = GroundPoint((float)luaL_checknumber(L, 1),
	                          (float)luaL_checknumber(L, 2),
	                          (float)luaL_checknumber(L, 3));
	CRestart::OverrideNextRestart(pos, (float)luaL_checknumber(L, 4));
	return 0;
}

// 367 DRAW_SHADOW: the shadow the byte code stored - the type, the place, the
// two direction vectors built from the angle and the length, then the intensity
// and the colour the shadow is drawn in.
static int
l_fx_drawshadow(lua_State *L)
{
	uint8 type = (uint8)luaL_checkinteger(L, 1);
	CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
	            (float)luaL_checknumber(L, 4));
	float angle = (float)luaL_checknumber(L, 5);
	float length = (float)luaL_checknumber(L, 6);
	float x, y;
	if(angle != 0.0f){
		y = Cos(angle) * length;
		x = Sin(angle) * length;
	}else{
		y = length;
		x = 0.0f;
	}
	float frontX = -x;
	float frontY = y;
	float sideX = y;
	float sideY = x;
	CShadows::StoreShadowToBeRendered(type, &pos, frontX, frontY, sideX, sideY,
	                                  (int16)luaL_checkinteger(L, 7),
	                                  (uint8)luaL_checkinteger(L, 8),
	                                  (uint8)luaL_checkinteger(L, 9),
	                                  (uint8)luaL_checkinteger(L, 10));
	return 0;
}

// 368 GET_PLAYER_HEADING: degrees, 0..360, of the player or of the car he is in.
static int
l_player_getheading(lua_State *L)
{
	lua_pushnumber(L, PedHeadingDegrees(PlayerPedAt(L, 1)));
	return 1;
}

// 369 SET_PLAYER_HEADING
static int
l_player_setheading(lua_State *L)
{
	SetPedHeading(PlayerPedAt(L, 1), (float)luaL_checknumber(L, 2));
	return 0;
}

// 370 GET_CHAR_HEADING
static int
l_peds_getheading(lua_State *L)
{
	lua_pushnumber(L, PedHeadingDegrees(PedAt(L, 1)));
	return 1;
}

// 371 SET_CHAR_HEADING
static int
l_peds_setheading(lua_State *L)
{
	SetPedHeading(PedAt(L, 1), (float)luaL_checknumber(L, 2));
	return 0;
}

// 372 GET_CAR_HEADING
static int
l_vehicles_getheading(lua_State *L)
{
	lua_pushnumber(L, HeadingDegrees(VehicleAt(L, 1)));
	return 1;
}

// 373 SET_CAR_HEADING
static int
l_vehicles_setheading(lua_State *L)
{
	VehicleAt(L, 1)->SetHeading(DEGTORAD((float)luaL_checknumber(L, 2)));
	return 0;
}

// 374 GET_OBJECT_HEADING
static int
l_objects_getheading(lua_State *L)
{
	lua_pushnumber(L, HeadingDegrees(ObjectAt(L, 1)));
	return 1;
}

// 375 SET_OBJECT_HEADING: the object is taken out of the world while its matrix
// turns, so the render and the collision box agree afterwards.
static int
l_objects_setheading(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	float heading = DEGTORAD((float)luaL_checknumber(L, 2));
	CWorld::Remove(object);
	object->SetHeading(heading);
	object->GetMatrix().UpdateRW();
	object->UpdateRwFrame();
	CWorld::Add(object);
	return 0;
}

// 376 IS_PLAYER_TOUCHING_OBJECT: whether what the player is - the car while he
// sits in one, himself on foot - has collided with the object.
static int
l_objects_isplayertouching(lua_State *L)
{
	CPed *ped = PlayerPedAt(L, 1);
	CObject *object = ObjectAt(L, 2);
	CPhysical *subject = ped->bInVehicle && ped->m_pMyVehicle ? (CPhysical*)ped->m_pMyVehicle
	                                                         : ped;
	lua_pushboolean(L, subject->GetHasCollidedWith(object));
	return 1;
}

// 377 IS_CHAR_TOUCHING_OBJECT
static int
l_objects_ischartouching(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CObject *object = ObjectAt(L, 2);
	CPhysical *subject = ped->bInVehicle && ped->m_pMyVehicle ? (CPhysical*)ped->m_pMyVehicle
	                                                         : ped;
	lua_pushboolean(L, subject->GetHasCollidedWith(object));
	return 1;
}

// 378 SET_PLAYER_AMMO: the body gave the weapon to player 0 whatever index the
// first argument held, and that is kept because it is what the command did.
static int
l_player_setammo(lua_State *L)
{
	luaL_checkinteger(L, 1);
	eWeaponType weapon = (eWeaponType)luaL_checkinteger(L, 2);
	uint32 ammo = (uint32)luaL_checkinteger(L, 3);
	CPlayerPed *ped = CWorld::Players[0].m_pPed;
	if(ped == nil)
		return luaL_error(L, "player.setAmmo: player 0 has no ped");
	ped->SetAmmo(weapon, ammo);
	return 0;
}

// 379 SET_CHAR_AMMO: the weapon's ammo in the character's hands.
static int
l_peds_setammo(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	eWeaponType weapon = (eWeaponType)luaL_checkinteger(L, 2);
	uint32 ammo = (uint32)luaL_checkinteger(L, 3);
	ped->SetAmmo(weapon, ammo);
	return 0;
}

// 380 SET_CAR_AMMO: no car carries a weapon in this build, so there is no ammo
// to give it and the command changes nothing.
static int
l_vehicles_setammo(lua_State *L)
{
	(void)L;
	return 0;
}

// 381 LOAD_CAMERA_SPLINE: the spline camera the cutscene code drives is loaded
// from a file the name would have to open; the command only names a text key,
// and nothing in the build maps a key to a path spline file, so nothing loads.
static int
l_camera_loadspline(lua_State *L)
{
	(void)L;
	return 0;
}

// 382 MOVE_CAMERA_ALONG_SPLINE: the position along the path is the camera's own
// field and the command's number is not a percent of the path (the engine's own
// value is 0..1), so nothing is moved.
static int
l_camera_movealongspline(lua_State *L)
{
	(void)L;
	return 0;
}

// 383 GET_CAMERA_POSITION_ALONG_SPLINE: how far along the loaded path the
// camera is, 0..1.
static int
l_camera_getpositionalongspline(lua_State *L)
{
	lua_pushnumber(L, TheCamera.GetPositionAlongSpline());
	return 1;
}

// 384 DECLARE_MISSION_FLAG: the "on a mission" flag is the Lua framework's now
// (missions.setFlag), so the variable space slot a converted script still
// passes is ignored.
static int
l_script_declaremissionflag(lua_State *L)
{
	(void)L;
	return 0;
}

// 385 DECLARE_MISSION_FLAG_FOR_CONTACT: the body did nothing, and nothing is
// what this does.
static int
l_script_declaremissionflagforcontact(lua_State *L)
{
	(void)L;
	return 0;
}

// 386 DECLARE_BASE_BRIEF_ID_FOR_CONTACT: the brief id a contact's later mission
// is found by is the script's own bookkeeping - the engine keeps no per-contact
// brief table - so the command changes nothing.
static int
l_script_declarebasebriefid(lua_State *L)
{
	(void)L;
	return 0;
}

// 387 IS_PLAYER_HEALTH_GREATER
static int
l_player_ishealthgreater(lua_State *L)
{
	CPlayerPed *ped = PlayerPedAt(L, 1);
	lua_pushboolean(L, ped->m_fHealth > (int32)luaL_checkinteger(L, 2));
	return 1;
}

// 388 IS_CHAR_HEALTH_GREATER
static int
l_peds_ishealthgreater(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	lua_pushboolean(L, ped->m_fHealth > (int32)luaL_checkinteger(L, 2));
	return 1;
}

// 389 IS_CAR_HEALTH_GREATER
static int
l_vehicles_ishealthgreater(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	lua_pushboolean(L, vehicle->m_fHealth > (int32)luaL_checkinteger(L, 2));
	return 1;
}

// 390 ADD_BLIP_FOR_CAR: a blip that follows the car, at the big size.
static int
l_radar_addforcar(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	int32 handle = CRadar::SetEntityBlip(BLIP_CAR, CPools::GetVehiclePool()->GetIndex(vehicle),
	                                     0, BLIP_DISPLAY_BOTH);
	CRadar::ChangeBlipScale(handle, 3);
	lua_pushinteger(L, handle);
	return 1;
}

// 391 ADD_BLIP_FOR_CHAR
static int
l_radar_addforchar(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	int32 handle = CRadar::SetEntityBlip(BLIP_CHAR, CPools::GetPedPool()->GetIndex(ped),
	                                     1, BLIP_DISPLAY_BOTH);
	CRadar::ChangeBlipScale(handle, 3);
	lua_pushinteger(L, handle);
	return 1;
}

// 392 ADD_BLIP_FOR_OBJECT
static int
l_radar_addforobject(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	int32 handle = CRadar::SetEntityBlip(BLIP_OBJECT, CPools::GetObjectPool()->GetIndex(object),
	                                     6, BLIP_DISPLAY_BOTH);
	CRadar::ChangeBlipScale(handle, 3);
	lua_pushinteger(L, handle);
	return 1;
}

// 393 ADD_BLIP_FOR_CONTACT_POINT
static int
l_radar_addforcontactpoint(lua_State *L)
{
	CVector pos = GroundPoint((float)luaL_checknumber(L, 1),
	                          (float)luaL_checknumber(L, 2),
	                          (float)luaL_checknumber(L, 3));
	int32 handle = CRadar::SetCoordBlip(BLIP_CONTACT_POINT, pos, 2, BLIP_DISPLAY_BOTH);
	CRadar::ChangeBlipScale(handle, 3);
	lua_pushinteger(L, handle);
	return 1;
}

// 394 ADD_BLIP_FOR_COORD
static int
l_radar_addforcoord(lua_State *L)
{
	CVector pos = GroundPoint((float)luaL_checknumber(L, 1),
	                          (float)luaL_checknumber(L, 2),
	                          (float)luaL_checknumber(L, 3));
	int32 handle = CRadar::SetCoordBlip(BLIP_COORD, pos, 5, BLIP_DISPLAY_BOTH);
	CRadar::ChangeBlipScale(handle, 3);
	lua_pushinteger(L, handle);
	return 1;
}

// 395 CHANGE_BLIP_DISPLAY
static int
l_radar_changedisplay(lua_State *L)
{
	CRadar::ChangeBlipDisplay((int32)luaL_checkinteger(L, 1),
	                          (eBlipDisplay)luaL_checkinteger(L, 2));
	return 0;
}

// 396 ADD_ONE_OFF_SOUND: the eight ids the byte code gave a front-end sample
// play from the menu, everything else is placed in the world by its id.
static int
l_audio_addoneoff(lua_State *L)
{
	CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
	            (float)luaL_checknumber(L, 3));
	int32 id = (int32)luaL_checkinteger(L, 4);

	switch(id){
	case SCRIPT_SOUND_PART_MISSION_COMPLETE:
		DMAudio.PlayFrontEndSound(SOUND_PART_MISSION_COMPLETE, 0);
		return 0;
	case SCRIPT_SOUND_RACE_START_3:
		DMAudio.PlayFrontEndSound(SOUND_RACE_START_3, 0);
		return 0;
	case SCRIPT_SOUND_RACE_START_2:
		DMAudio.PlayFrontEndSound(SOUND_RACE_START_2, 0);
		return 0;
	case SCRIPT_SOUND_RACE_START_1:
		DMAudio.PlayFrontEndSound(SOUND_RACE_START_1, 0);
		return 0;
	case SCRIPT_SOUND_RACE_START_GO:
		DMAudio.PlayFrontEndSound(SOUND_RACE_START_GO, 0);
		return 0;
	case SCRIPT_SOUND_AMMUNATION_BUY_WEAPON:
		DMAudio.PlayFrontEndSound(SOUND_PICKUP_WEAPON_BOUGHT, 0);
		return 0;
	case SCRIPT_SOUND_AMMUNATION_BUY_WEAPON_DENIED:
		DMAudio.PlayFrontEndSound(SOUND_GARAGE_NO_MONEY, 0);
		return 0;
	case SCRIPT_SOUND_IMRAN_ARM_BOMB:
		DMAudio.PlayFrontEndSound(SOUND_AMMUNATION_IMRAN_ARM_BOMB, 0);
		return 0;
	default:
		break;
	}

	if(!DMAudio.IsAudioInitialised())
		return 0;
	cAudioScriptObject *obj = new cAudioScriptObject();
	obj->Posn = pos;
	obj->AudioId = (int16)id;
	obj->AudioEntity = AEHANDLE_NONE;
	DMAudio.CreateOneShotScriptObject(obj);
	return 0;
}

// 397 ADD_CONTINUOUS_SOUND: a looping sound at a place, until REMOVE_SOUND is
// given its handle. Without an audio device there is no handle, so the answer
// is -1, which is what the body stored then.
static int
l_audio_addcontinuous(lua_State *L)
{
	CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
	            (float)luaL_checknumber(L, 3));
	int32 id = (int32)luaL_checkinteger(L, 4);

	if(!DMAudio.IsAudioInitialised()){
		lua_pushinteger(L, -1);
		return 1;
	}
	cAudioScriptObject *obj = new cAudioScriptObject();
	obj->Posn = pos;
	obj->AudioId = (int16)id;
	obj->AudioEntity = DMAudio.CreateLoopingScriptObject(obj);
	lua_pushinteger(L, CPools::GetAudioScriptObjectPool()->GetIndex(obj));
	return 1;
}

// 398 REMOVE_SOUND: the handle stops the sound and frees the slot. A handle
// that names nothing is not an error, as the body had it.
static int
l_audio_remove(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	cAudioScriptObject *obj = handle >= 0 ? CPools::GetAudioScriptObjectPool()->GetAt(handle)
	                                      : nil;
	if(obj == nil){
		debug("REMOVE_SOUND - Sound doesn't exist\n");
		return 0;
	}
	DMAudio.DestroyLoopingScriptObject(obj->AudioEntity);
	delete obj;
	return 0;
}

// ---------------------------------------------------------------- 400..499

// 399 IS_CAR_STUCK_ON_ROOF, 400 ADD_UPSIDEDOWN_CAR_CHECK and 401
// REMOVE_UPSIDEDOWN_CAR_CHECK: the two lists CUpsideDownCarCheck kept are
// scripts/core/vehiclechecks.lua's now, and the commands that own them are
// written there, so the methods ask the same module - through the call the
// per-tick step uses - and a script that removes core/cmd.lua's overrides still
// gets the same answers.
static int
l_vehicles_isstuckonroof(lua_State *L)
{
	lua_pushinteger(L, (int32)luaL_checkinteger(L, 1));
	if(!CLuaVM::CallMethod(L, "vehiclechecks", "isUpsideDownForAWhile", 1, 1))
		lua_pushboolean(L, false);
	return 1;
}

static int
l_vehicles_addupsidedowncheck(lua_State *L)
{
	lua_pushinteger(L, (int32)luaL_checkinteger(L, 1));
	CLuaVM::CallMethod(L, "vehiclechecks", "addUpsideDown", 1, 0);
	return 0;
}

static int
l_vehicles_removeupsidedowncheck(lua_State *L)
{
	lua_pushinteger(L, (int32)luaL_checkinteger(L, 1));
	CLuaVM::CallMethod(L, "vehiclechecks", "removeUpsideDown", 1, 0);
	return 0;
}

// 402 SET_CHAR_OBJ_WAIT_ON_FOOT
static int
l_peds_setobjwaitonfoot(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_WAIT_ON_FOOT);
	return 0;
}

// 403 SET_CHAR_OBJ_FLEE_ON_FOOT_TILL_SAFE
static int
l_peds_setobjfleeonfoottillsafe(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_FLEE_CHAR_ON_FOOT_TILL_SAFE);
	return 0;
}

// 404 SET_CHAR_OBJ_GUARD_SPOT: the spot is a coordinate, the ground height when
// its z is under the map floor.
static int
l_peds_setobjguardspot(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CVector pos = GroundPoint((float)luaL_checknumber(L, 2),
	                          (float)luaL_checknumber(L, 3),
	                          (float)luaL_checknumber(L, 4));
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_GUARD_SPOT, pos);
	return 0;
}

// 405 SET_CHAR_OBJ_GUARD_AREA: the box corners in either order, the centre of
// the box on the ground, and half its smaller side as the radius the character
// guards with. The byte code passed the radius into SetObjective, which this
// build's overload for the spot does not take, so the field it filled is set
// after it.
static int
l_peds_setobjguardarea(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	float infX = (float)luaL_checknumber(L, 2);
	float infY = (float)luaL_checknumber(L, 3);
	float supX = (float)luaL_checknumber(L, 4);
	float supY = (float)luaL_checknumber(L, 5);
	if(infX > supX){ float t = infX; infX = supX; supX = t; }
	if(infY > supY){ float t = infY; infY = supY; supY = t; }
	CVector pos;
	pos.x = (infX + supX) / 2;
	pos.y = (infY + supY) / 2;
	pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	float radius = pos.x - infX;
	if(pos.y - infY > radius)
		radius = pos.y - infY;
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_GUARD_SPOT, pos);
	ped->m_radiusToGuard = radius;
	return 0;
}

// 406 SET_CHAR_OBJ_WAIT_IN_CAR
static int
l_peds_setobjwaitincar(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_WAIT_IN_CAR);
	return 0;
}

// The player area tests, one body with the opcode's choices passed in: 2D or
// 3D, whether the player must be standing still, and whether the answer wants
// him on foot, in a car or either.
static int
l_player_areabox(lua_State *L, bool b3D, bool wantStopped, eAreaKind kind)
{
	CPlayerInfo *info = PlayerAt(L, 1);
	CPlayerPed *ped = info->m_pPed;
	if(ped == nil)
		return luaL_error(L, "player: player %d has no ped", (int32)luaL_checkinteger(L, 1));
	CPlaceable *place = ped->bInVehicle && ped->m_pMyVehicle ? (CPlaceable*)ped->m_pMyVehicle
	                                                        : (CPlaceable*)ped;
	bool stopped = wantStopped && CTheScripts::IsPlayerStopped(info);
	lua_pushboolean(L, AreaBox(L, 2, b3D, place, wantStopped, stopped,
	                           ped->bInVehicle, kind));
	return 1;
}

// 407 IS_PLAYER_IN_AREA_ON_FOOT_2D
static int
l_player_isinareaonfoot2d(lua_State *L)
{
	return l_player_areabox(L, false, false, AREA_ON_FOOT);
}

// 408 IS_PLAYER_IN_AREA_IN_CAR_2D
static int
l_player_isinareaincar2d(lua_State *L)
{
	return l_player_areabox(L, false, false, AREA_IN_CAR);
}

// 409 IS_PLAYER_STOPPED_IN_AREA_2D
static int
l_player_isstoppedinarea2d(lua_State *L)
{
	return l_player_areabox(L, false, true, AREA_ANY);
}

// 410 IS_PLAYER_STOPPED_IN_AREA_ON_FOOT_2D
static int
l_player_isstoppedinareaonfoot2d(lua_State *L)
{
	return l_player_areabox(L, false, true, AREA_ON_FOOT);
}

// 411 IS_PLAYER_STOPPED_IN_AREA_IN_CAR_2D
static int
l_player_isstoppedinareaincar2d(lua_State *L)
{
	return l_player_areabox(L, false, true, AREA_IN_CAR);
}

// 412 IS_PLAYER_IN_AREA_ON_FOOT_3D
static int
l_player_isinareaonfoot3d(lua_State *L)
{
	return l_player_areabox(L, true, false, AREA_ON_FOOT);
}

// 413 IS_PLAYER_IN_AREA_IN_CAR_3D
static int
l_player_isinareaincar3d(lua_State *L)
{
	return l_player_areabox(L, true, false, AREA_IN_CAR);
}

// 414 IS_PLAYER_STOPPED_IN_AREA_3D
static int
l_player_isstoppedinarea3d(lua_State *L)
{
	return l_player_areabox(L, true, true, AREA_ANY);
}

// 415 IS_PLAYER_STOPPED_IN_AREA_ON_FOOT_3D
static int
l_player_isstoppedinareaonfoot3d(lua_State *L)
{
	return l_player_areabox(L, true, true, AREA_ON_FOOT);
}

// 416 IS_PLAYER_STOPPED_IN_AREA_IN_CAR_3D
static int
l_player_isstoppedinareaincar3d(lua_State *L)
{
	return l_player_areabox(L, true, true, AREA_IN_CAR);
}

// The character area tests, with the same choices. CTheScripts::IsPedStopped is
// the body's own answer, and the car's place is tested while he sits in one.
static int
l_peds_areabox(lua_State *L, bool b3D, bool wantStopped, eAreaKind kind)
{
	CPed *ped = PedAt(L, 1);
	CPlaceable *place = ped->bInVehicle && ped->m_pMyVehicle ? (CPlaceable*)ped->m_pMyVehicle
	                                                        : (CPlaceable*)ped;
	bool stopped = wantStopped && CTheScripts::IsPedStopped(ped);
	lua_pushboolean(L, AreaBox(L, 2, b3D, place, wantStopped, stopped,
	                           ped->bInVehicle, kind));
	return 1;
}

// 417 IS_CHAR_IN_AREA_ON_FOOT_2D
static int
l_peds_isinareaonfoot2d(lua_State *L)
{
	return l_peds_areabox(L, false, false, AREA_ON_FOOT);
}

// 418 IS_CHAR_IN_AREA_IN_CAR_2D
static int
l_peds_isinareaincar2d(lua_State *L)
{
	return l_peds_areabox(L, false, false, AREA_IN_CAR);
}

// 419 IS_CHAR_STOPPED_IN_AREA_2D
static int
l_peds_isstoppedinarea2d(lua_State *L)
{
	return l_peds_areabox(L, false, true, AREA_ANY);
}

// 420 IS_CHAR_STOPPED_IN_AREA_ON_FOOT_2D
static int
l_peds_isstoppedinareaonfoot2d(lua_State *L)
{
	return l_peds_areabox(L, false, true, AREA_ON_FOOT);
}

// 421 IS_CHAR_STOPPED_IN_AREA_IN_CAR_2D
static int
l_peds_isstoppedinareaincar2d(lua_State *L)
{
	return l_peds_areabox(L, false, true, AREA_IN_CAR);
}

// 422 IS_CHAR_IN_AREA_ON_FOOT_3D
static int
l_peds_isinareaonfoot3d(lua_State *L)
{
	return l_peds_areabox(L, true, false, AREA_ON_FOOT);
}

// 423 IS_CHAR_IN_AREA_IN_CAR_3D
static int
l_peds_isinareaincar3d(lua_State *L)
{
	return l_peds_areabox(L, true, false, AREA_IN_CAR);
}

// 424 IS_CHAR_STOPPED_IN_AREA_3D
static int
l_peds_isstoppedinarea3d(lua_State *L)
{
	return l_peds_areabox(L, true, true, AREA_ANY);
}

// 425 IS_CHAR_STOPPED_IN_AREA_ON_FOOT_3D
static int
l_peds_isstoppedinareaonfoot3d(lua_State *L)
{
	return l_peds_areabox(L, true, true, AREA_ON_FOOT);
}

// 426 IS_CHAR_STOPPED_IN_AREA_IN_CAR_3D
static int
l_peds_isstoppedinareaincar3d(lua_State *L)
{
	return l_peds_areabox(L, true, true, AREA_IN_CAR);
}

// 427 IS_CAR_STOPPED_IN_AREA_2D and 428 _3D: the car stopped, then inside.
static int
l_vehicles_isstoppedinareabox(lua_State *L, bool b3D)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	bool stopped = CTheScripts::IsVehicleStopped(vehicle);
	lua_pushboolean(L, AreaBox(L, 2, b3D, vehicle, true, stopped, false, AREA_ANY));
	return 1;
}

// 427 IS_CAR_STOPPED_IN_AREA_2D
static int
l_vehicles_isstoppedinarea2d(lua_State *L)
{
	return l_vehicles_isstoppedinareabox(L, false);
}

// 428 IS_CAR_STOPPED_IN_AREA_3D
static int
l_vehicles_isstoppedinarea3d(lua_State *L)
{
	return l_vehicles_isstoppedinareabox(L, true);
}

// The car LOCATE_* bodies: a centre and three half widths around the car's
// place, with the stopped form answering false before the box is looked at.
static int
l_vehicles_locatebox(lua_State *L, bool b3D, bool wantStopped)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	bool stopped = !wantStopped || CTheScripts::IsVehicleStopped(vehicle);
	CVector centre;
	float dX, dY, dZ;
	bool debug;
	ReadAroundBox(L, 2, b3D, &centre, &dX, &dY, &dZ, &debug);
	CVector pos = vehicle->GetPosition();
	bool inside = stopped &&
		centre.x - dX <= pos.x && centre.x + dX >= pos.x &&
		centre.y - dY <= pos.y && centre.y + dY >= pos.y &&
		(!b3D || (centre.z - dZ <= pos.z && centre.z + dZ >= pos.z));
	AroundBoxDraw(L, centre, dX, dY, dZ, b3D, debug);
	lua_pushboolean(L, inside);
	return 1;
}

// 429 LOCATE_CAR_2D
static int
l_vehicles_locate2d(lua_State *L)
{
	return l_vehicles_locatebox(L, false, false);
}

// 430 LOCATE_STOPPED_CAR_2D
static int
l_vehicles_locatestopped2d(lua_State *L)
{
	return l_vehicles_locatebox(L, false, true);
}

// 431 LOCATE_CAR_3D
static int
l_vehicles_locate3d(lua_State *L)
{
	return l_vehicles_locatebox(L, true, false);
}

// 432 LOCATE_STOPPED_CAR_3D
static int
l_vehicles_locatestopped3d(lua_State *L)
{
	return l_vehicles_locatebox(L, true, true);
}

// 433 GIVE_WEAPON_TO_PLAYER: the weapon and its slot, which becomes the one in
// his hands.
static int
l_player_giveweapon(lua_State *L)
{
	CPlayerPed *ped = PlayerPedAt(L, 1);
	eWeaponType weapon = (eWeaponType)luaL_checkinteger(L, 2);
	uint32 ammo = (uint32)luaL_checkinteger(L, 3);
	ped->m_nSelectedWepSlot = ped->GiveWeapon(weapon, ammo);
	return 0;
}

// 435 GIVE_WEAPON_TO_CAR: no car carries a weapon in this build - nothing keeps
// a weapon type or its ammo on a vehicle - so there is nothing to give it and
// the command changes nothing.
static int
l_vehicles_giveweapon(lua_State *L)
{
	(void)L;
	return 0;
}

// 436 SET_PLAYER_CONTROL: on makes the player safe from the police and the
// medics again; off lets the game take him back. The "serg1" script (Four Iron)
// also clears the follow path it left the player on, and the name the running
// thread has is what names the script here.
static int
l_player_setcontrol(lua_State *L)
{
	CPlayerInfo *player = PlayerAt(L, 1);
	// No ped (the frontend, or a mission run from the console there): there is
	// nobody to make safe, and MakePlayerSafe would dereference nil.
	if(player->m_pPed == nil)
		return 0;
	if(luaL_checkinteger(L, 2)){
		player->MakePlayerSafe(false);
		if(player->m_pPed && strcmp(CScriptThreads::Current(), "serg1") == 0)
			player->m_pPed->ClearFollowPath();
	}else
		player->MakePlayerSafe(true);
	return 0;
}

// 437 FORCE_WEATHER: the weather the game waits for after the current one.
static int
l_clock_forceweather(lua_State *L)
{
	CWeather::ForceWeather((int16)luaL_checkinteger(L, 1));
	return 0;
}

// 438 FORCE_WEATHER_NOW: switched to at once.
static int
l_clock_forceweathernow(lua_State *L)
{
	CWeather::ForceWeatherNow((int16)luaL_checkinteger(L, 1));
	return 0;
}

// 439 RELEASE_WEATHER: the game's own weather again.
static int
l_clock_releaseweather(lua_State *L)
{
	(void)L;
	CWeather::ReleaseWeather();
	return 0;
}

// 440 SET_CURRENT_PLAYER_WEAPON: the slot of the weapon he carries becomes the
// selected one. The body walked every slot and kept the last match.
static int
l_player_setcurrentweapon(lua_State *L)
{
	CPlayerPed *ped = PlayerPedAt(L, 1);
	int32 type = (int32)luaL_checkinteger(L, 2);
	for(int i = 0; i < TOTAL_WEAPON_SLOTS; i++)
		if(ped->m_weapons[i].m_eWeaponType == type)
			ped->m_nSelectedWepSlot = i;
	return 0;
}

// 441 SET_CURRENT_CHAR_WEAPON: the same for a character, into his hands.
static int
l_peds_setcurrentweapon(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	int32 type = (int32)luaL_checkinteger(L, 2);
	for(int i = 0; i < TOTAL_WEAPON_SLOTS; i++)
		if(ped->m_weapons[i].m_eWeaponType == type)
			ped->SetCurrentWeapon(i);
	return 0;
}

// 442 SET_CURRENT_CAR_WEAPON: as GIVE_WEAPON_TO_CAR, a car has no weapon to
// select, so nothing is selected.
static int
l_vehicles_setcurrentweapon(lua_State *L)
{
	(void)L;
	return 0;
}

// 443 GET_OBJECT_COORDINATES
static int
l_objects_getcoordinates(lua_State *L)
{
	CVector pos = ObjectAt(L, 1)->GetPosition();
	lua_pushnumber(L, pos.x);
	lua_pushnumber(L, pos.y);
	lua_pushnumber(L, pos.z);
	return 3;
}

// 444 SET_OBJECT_COORDINATES: a teleport, which takes the object out of the
// world and puts it back, and the traffic around it moved aside.
static int
l_objects_setcoordinates(lua_State *L)
{
	CObject *object = ObjectAt(L, 1);
	CVector pos = GroundPoint((float)luaL_checknumber(L, 2),
	                          (float)luaL_checknumber(L, 3),
	                          (float)luaL_checknumber(L, 4));
	object->Teleport(pos);
	CTheScripts::ClearSpaceForMissionEntity(pos, object);
	return 0;
}

// 445 GET_GAME_TIMER: milliseconds since the game started, counting through a
// load.
static int
l_game_getgametimer(lua_State *L)
{
	(void)L;
	lua_pushinteger(L, CTimer::GetTimeInMilliseconds());
	return 1;
}


// 446 TURN_CHAR_TO_FACE_COORD
static int
l_peds_turntofacecoord(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	TurnPedToFace(ped, (float)luaL_checknumber(L, 2),
	              (float)luaL_checknumber(L, 3));
	return 0;
}

// 447 TURN_PLAYER_TO_FACE_COORD
static int
l_player_turntofacecoord(lua_State *L)
{
	TurnPedToFace(PlayerPedAt(L, 1), (float)luaL_checknumber(L, 2),
	              (float)luaL_checknumber(L, 3));
	return 0;
}

// 448 STORE_WANTED_LEVEL: the level the player has, as the result slot held it.
static int
l_game_storewantedlevel(lua_State *L)
{
	lua_pushinteger(L, PlayerPedAt(L, 1)->m_pWanted->GetWantedLevel());
	return 1;
}

// 450 MARK_CHAR_AS_NO_LONGER_NEEDED: the population may keep him, drive him
// away and forget him again. A handle that is already gone releases nothing and
// is not an error, as the body had it, and the cleanup entry goes either way.
static int
l_peds_markasnolongerneeded(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	CTheScripts::CleanUpThisPed(PedOrNil(L, 1));
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_CHAR);
	return 0;
}

// 451 MARK_CAR_AS_NO_LONGER_NEEDED
static int
l_vehicles_markasnolongerneeded(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	CTheScripts::CleanUpThisVehicle(VehicleOrNil(L, 1));
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_CAR);
	return 0;
}

// 452 MARK_OBJECT_AS_NO_LONGER_NEEDED
static int
l_objects_markasnolongerneeded(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	CTheScripts::CleanUpThisObject(ObjectOrNil(L, 1));
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_OBJECT);
	return 0;
}

// 453 DONT_REMOVE_CHAR: the cleanup list stops naming him, whether or not this
// script is a mission.
static int
l_peds_dontremove(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	PedAt(L, 1);
	CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_CHAR);
	return 0;
}

// 454 DONT_REMOVE_CAR
static int
l_vehicles_dontremove(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	VehicleAt(L, 1);
	CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_CAR);
	return 0;
}

// 455 DONT_REMOVE_OBJECT
static int
l_objects_dontremove(lua_State *L)
{
	int32 handle = (int32)luaL_checkinteger(L, 1);
	ObjectAt(L, 1);
	CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_OBJECT);
	return 0;
}

// 456 CREATE_CHAR_AS_PASSENGER: the seat of an existing car, filled the way the
// body did it. The ped type decides the class, the model is its name
// (scripts/core/cmd.lua translates the script's number) with the same special
// cases as CREATE_CHAR, and a seat below zero takes the first one free.
static int
l_peds_createaspassenger(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	int32 pedType = (int32)luaL_checkinteger(L, 2);
	int32 model = LuaModelSlot(L, 3, "peds.createAsPassenger");
	int32 seat = (int32)luaL_checkinteger(L, 4);

	int32 mi = model;
	if(mi == MI_COP){
		if(pedType == PEDTYPE_COP)
			model = COP_STREET;
	}else if(mi == MI_SWAT){
		if(pedType == PEDTYPE_COP)
			model = COP_SWAT;
	}else if(mi == MI_FBI){
		if(pedType == PEDTYPE_COP)
			model = COP_FBI;
	}else if(mi == MI_ARMY){
		if(pedType == PEDTYPE_COP)
			model = COP_ARMY;
	}else if(mi == MI_MEDIC){
		if(pedType == PEDTYPE_EMERGENCY)
			model = PEDTYPE_EMERGENCY;
	}else if(mi == MI_FIREMAN){
		if(pedType == PEDTYPE_FIREMAN)
			model = PEDTYPE_FIREMAN;
	}

	CPed *ped;
	if(pedType == PEDTYPE_COP)
		ped = new CCopPed((eCopType)model);
	else if(pedType == PEDTYPE_EMERGENCY || pedType == PEDTYPE_FIREMAN)
		ped = new CEmergencyPed(model);
	else
		ped = new CCivilianPed((ePedType)pedType, model);
	ped->CharCreatedBy = MISSION_CHAR;
	ped->bRespondsToThreats = false;
	ped->bAllowMedicsToReviveMe = false;
	ped->bIsPlayerFriend = false;
	if(vehicle->bIsBus)
		ped->bRenderPedInCar = false;
	ped->SetPosition(vehicle->GetPosition());
	ped->SetOrientation(0.0f, 0.0f, 0.0f);
	CPopulation::ms_nTotalMissionPeds++;
	CWorld::Add(ped);
	if(seat >= 0)
		vehicle->AddPassenger(ped, (uint8)seat);
	else
		vehicle->AddPassenger(ped);
	ped->m_pMyVehicle = vehicle;
	ped->m_pMyVehicle->RegisterReference((CEntity**)&ped->m_pMyVehicle);
	ped->bInVehicle = true;
	ped->SetPedState(PED_DRIVING);
	ped->bUsesCollision = false;
	ped->AddInCarAnims(vehicle, false);
	CVector pos = ped->GetPosition();
	ped->m_nZoneLevel = CTheZones::GetLevelFromPosition(&pos);

	int32 handle = CPools::GetPedPool()->GetIndex(ped);
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CHAR);
	lua_pushinteger(L, handle);
	return 1;
}

// 457 SET_CHAR_OBJ_KILL_CHAR_ON_FOOT
static int
l_peds_setobjkillonfoot(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, PedOrNil(L, 2));
	return 0;
}

// 458 SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT
static int
l_player_setcharobjkillonfoot(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CPed *target = PlayerAt(L, 2)->m_pPed;
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, target);
	return 0;
}

// 459 SET_CHAR_OBJ_KILL_CHAR_ANY_MEANS
static int
l_peds_setobjkillanymeans(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_KILL_CHAR_ANY_MEANS, PedOrNil(L, 2));
	return 0;
}

// 460 SET_CHAR_OBJ_KILL_PLAYER_ANY_MEANS
static int
l_player_setcharobjkillanymeans(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CPed *target = PlayerAt(L, 2)->m_pPed;
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_KILL_CHAR_ANY_MEANS, target);
	return 0;
}

// 461 SET_CHAR_OBJ_FLEE_CHAR_ON_FOOT_TILL_SAFE: the run-away-until-safe form,
// with the character to flee from.
static int
l_peds_setcharobjfleeonfoottillsafe(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CPed *target = PedAt(L, 2);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_FLEE_CHAR_ON_FOOT_TILL_SAFE, target);
	return 0;
}

// 462 SET_CHAR_OBJ_FLEE_PLAYER_ON_FOOT_TILL_SAFE
static int
l_player_setcharobjfleeonfoottillsafe(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CPed *target = PlayerAt(L, 2)->m_pPed;
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_FLEE_CHAR_ON_FOOT_TILL_SAFE, target);
	return 0;
}

// 463 SET_CHAR_OBJ_FLEE_CHAR_ON_FOOT_ALWAYS
static int
l_peds_setobjfleeonfootalways(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_FLEE_CHAR_ON_FOOT_ALWAYS, PedOrNil(L, 2));
	return 0;
}

// 464 SET_CHAR_OBJ_FLEE_PLAYER_ON_FOOT_ALWAYS
static int
l_player_setcharobjfleeonfootalways(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CPed *target = PlayerAt(L, 2)->m_pPed;
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_FLEE_CHAR_ON_FOOT_ALWAYS, target);
	return 0;
}

// 465 SET_CHAR_OBJ_GOTO_CHAR_ON_FOOT
static int
l_peds_setobjgotoonfoot(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_GOTO_CHAR_ON_FOOT, PedOrNil(L, 2));
	return 0;
}

// 466 SET_CHAR_OBJ_GOTO_PLAYER_ON_FOOT
static int
l_player_setcharobjgotoonfoot(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	CPed *target = PlayerAt(L, 2)->m_pPed;
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_GOTO_CHAR_ON_FOOT, target);
	return 0;
}

// 467 SET_CHAR_OBJ_LEAVE_CAR: the car is only named, the body did not insist it
// exists.
static int
l_peds_setobjleavecar(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_LEAVE_CAR, (void*)VehicleOrNil(L, 2));
	return 0;
}

// 468 SET_CHAR_OBJ_ENTER_CAR_AS_PASSENGER
static int
l_peds_setobjentercaraspassenger(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_PASSENGER, (void*)VehicleOrNil(L, 2));
	return 0;
}

// 469 SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER
static int
l_peds_setobjentercarasdriver(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, (void*)VehicleOrNil(L, 2));
	return 0;
}

// 470 SET_CHAR_OBJ_FOLLOW_CAR_IN_CAR: the command names only the character, and
// the car the objective drives after is not part of it - the byte code has no
// case for it either - so nothing is set.
static int
l_peds_setobjfollowcarincar(lua_State *L)
{
	(void)L;
	return 0;
}

// 471 SET_CHAR_OBJ_FIRE_AT_OBJECT_FROM_VEHICLE: the object to fire at is not a
// part of the command either, so nothing is set.
static int
l_objects_setcharobjfireatfromvehicle(lua_State *L)
{
	(void)L;
	return 0;
}

// 472 SET_CHAR_OBJ_DESTROY_OBJECT: the object is the target, and the body did
// not insist it exists.
static int
l_objects_setcharobjdestroy(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_DESTROY_OBJECT, (void*)ObjectOrNil(L, 2));
	return 0;
}

// 473 SET_CHAR_OBJ_DESTROY_CAR
static int
l_peds_setobjdestroycar(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_DESTROY_CAR, (void*)VehicleOrNil(L, 2));
	return 0;
}

// 474 SET_CHAR_OBJ_GOTO_AREA_ON_FOOT: the box corners in either order, the
// centre on the ground and half the smaller side as the radius, the same box
// SET_CHAR_OBJ_GUARD_AREA builds. The radius goes into the spot's own field
// because this build's SetObjective takes no radius.
static int
l_peds_setobjgotoareaonfoot(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	float infX = (float)luaL_checknumber(L, 2);
	float infY = (float)luaL_checknumber(L, 3);
	float supX = (float)luaL_checknumber(L, 4);
	float supY = (float)luaL_checknumber(L, 5);
	if(infX > supX){ float t = infX; infX = supX; supX = t; }
	if(infY > supY){ float t = infY; infY = supY; supY = t; }
	CVector pos;
	pos.x = (infX + supX) / 2;
	pos.y = (infY + supY) / 2;
	pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	float radius = pos.x - infX;
	if(pos.y - infY > radius)
		radius = pos.y - infY;
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_GOTO_AREA_ON_FOOT, pos);
	ped->m_radiusToGuard = radius;
	return 0;
}

// 475 SET_CHAR_OBJ_GOTO_AREA_IN_CAR: the area is not part of the command (only
// the character is), so there is nowhere to drive to and nothing is set.
static int
l_peds_setobjgotoareaincar(lua_State *L)
{
	(void)L;
	return 0;
}

// 476 SET_CHAR_OBJ_FOLLOW_CAR_ON_FOOT_WITH_OFFSET: the car and the offset are
// not part of the command either, so nothing is set.
static int
l_peds_setobjfollowcaronfootwithoffset(lua_State *L)
{
	(void)L;
	return 0;
}

// 477 SET_CHAR_OBJ_GUARD_ATTACK: no area or spot to guard is named, so nothing
// is set.
static int
l_peds_setobjguardattack(lua_State *L)
{
	(void)L;
	return 0;
}

// 478 SET_CHAR_AS_LEADER: no reset of the objective flag in the body, and the
// target it names is not asserted.
static int
l_peds_setasleader(lua_State *L)
{
	PedAt(L, 1)->SetObjective(OBJECTIVE_SET_LEADER, (void*)PedOrNil(L, 2));
	return 0;
}

// 479 SET_PLAYER_AS_LEADER
static int
l_player_setasleader(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	ped->SetObjective(OBJECTIVE_SET_LEADER, (void*)PlayerAt(L, 2)->m_pPed);
	return 0;
}

// 480 LEAVE_GROUP
static int
l_script_leavegroup(lua_State *L)
{
	PedAt(L, 1)->ClearLeader();
	return 0;
}

// 481 SET_CHAR_OBJ_FOLLOW_ROUTE: the route and the point on it, both small
// numbers the byte code kept as int16.
static int
l_peds_setobjfollowroute(lua_State *L)
{
	CPed *ped = PedAt(L, 1);
	int16 route = (int16)luaL_checkinteger(L, 2);
	int16 point = (int16)luaL_checkinteger(L, 3);
	ped->bScriptObjectiveCompleted = false;
	ped->SetObjective(OBJECTIVE_FOLLOW_ROUTE, route, point);
	return 0;
}

// 482 ADD_ROUTE_POINT: the route, then its coordinate, with no ground height
// worked out, as the body passed it.
static int
l_script_addroutepoint(lua_State *L)
{
	int16 route = (int16)luaL_checkinteger(L, 1);
	CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
	            (float)luaL_checknumber(L, 4));
	CRouteNode::AddRoutePoint(route, pos);
	return 0;
}

// 483 PRINT_WITH_NUMBER_BIG: the key, the number, how long it stays, the style.
// The engine takes the style one lower, and the five slots the line does not
// fill are -1, as the body passed them.
static int
l_messages_printwithnumberbig(lua_State *L)
{
	wchar *text = KeyText(L, 1);
	int32 number = (int32)luaL_checkinteger(L, 2);
	uint32 time = (uint32)luaL_checkinteger(L, 3);
	uint16 style = (uint16)(luaL_checkinteger(L, 4) - 1);
	CMessages::AddBigMessageWithNumber(text, time, style, number, -1, -1, -1, -1, -1);
	return 0;
}

// 485 PRINT_WITH_NUMBER_NOW: the numbered message, replacing what is showing
// rather than waiting its turn. Same argument order as PRINT_WITH_NUMBER: the
// key, the number, how long it stays, the position.
static int
l_messages_printwithnumbernow(lua_State *L)
{
	wchar *text = KeyText(L, 1);
	int32 number = (int32)luaL_checkinteger(L, 2);
	uint32 time = (uint32)luaL_checkinteger(L, 3);
	uint16 pos = (uint16)luaL_checkinteger(L, 4);
	CMessages::AddMessageJumpQWithNumber(text, time, pos, number, -1, -1, -1, -1, -1);
	return 0;
}

// 486 PRINT_WITH_NUMBER_SOON: the numbered message, queued behind what is
// showing rather than jumping the queue. Same arguments as PRINT_WITH_NUMBER:
// the key, the number, how long it stays, the position.
static int
l_messages_printwithnumbersoon(lua_State *L)
{
	wchar *text = KeyText(L, 1);
	int32 number = (int32)luaL_checkinteger(L, 2);
	uint32 time = (uint32)luaL_checkinteger(L, 3);
	uint16 pos = (uint16)luaL_checkinteger(L, 4);
	CMessages::AddMessageSoonWithNumber(text, time, pos, number, -1, -1, -1, -1, -1);
	return 0;
}

// 487 SWITCH_ROADS_ON and 488 SWITCH_ROADS_OFF: the road nodes in the box stop
// carrying traffic, or start again. The corners may come in either order, so
// the three pairs are sorted first, the way the body did it.
static void
SwitchRoadsInBox(lua_State *L, bool off)
{
	float infX = (float)luaL_checknumber(L, 1);
	float infY = (float)luaL_checknumber(L, 2);
	float infZ = (float)luaL_checknumber(L, 3);
	float supX = (float)luaL_checknumber(L, 4);
	float supY = (float)luaL_checknumber(L, 5);
	float supZ = (float)luaL_checknumber(L, 6);
	if(infX > supX){ float t = infX; infX = supX; supX = t; }
	if(infY > supY){ float t = infY; infY = supY; supY = t; }
	if(infZ > supZ){ float t = infZ; infZ = supZ; supZ = t; }
	ThePaths.SwitchRoadsOffInArea(infX, supX, infY, supY, infZ, supZ, off);
}

// 487 SWITCH_ROADS_ON
static int
l_script_switchroads(lua_State *L)
{
	SwitchRoadsInBox(L, false);
	return 0;
}

// 488 SWITCH_ROADS_OFF
static int
l_script_switchroadsoff(lua_State *L)
{
	SwitchRoadsInBox(L, true);
	return 0;
}

// 489 GET_NUMBER_OF_PASSENGERS: the driver is not a passenger.
static int
l_script_getnumberofpassengers(lua_State *L)
{
	lua_pushinteger(L, VehicleAt(L, 1)->m_nNumPassengers);
	return 1;
}

// 490 GET_MAXIMUM_NUMBER_OF_PASSENGERS
static int
l_script_getmaximumnumberofpassengers(lua_State *L)
{
	lua_pushinteger(L, VehicleAt(L, 1)->m_nNumMaxPassengers);
	return 1;
}

// 493 CLEAR_CHAR_THREAT_SEARCH: the character stops looking for things to fear.
// The flags are a bit set, and the opcode cleared all of them.
static int
l_peds_clearthreatsearch(lua_State *L)
{
	PedAt(L, 1)->m_fearFlags = 0;
	return 0;
}

// 494 ACTIVATE_CRANE: the crane the ten numbers describe - the box it works in,
// where it drops what it carries, and its heading in degrees. It is neither a
// crusher nor the military crane, which the game's own cranes are.
static int
l_script_activatecrane(lua_State *L)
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
	if(infX > supX){ float t = infX; infX = supX; supX = t; }
	if(infY > supY){ float t = infY; infY = supY; supY = t; }
	CCranes::ActivateCrane(infX, supX, infY, supY, dropX, dropY, dropZ,
	                       DEGTORAD(heading), false, false, posX, posY);
	return 0;
}

// 495 DEACTIVATE_CRANE: off the crane at that place.
static int
l_script_deactivatecrane(lua_State *L)
{
	CCranes::DeActivateCrane((float)luaL_checknumber(L, 1),
	                         (float)luaL_checknumber(L, 2));
	return 0;
}

// 496 SET_MAX_WANTED_LEVEL
static int
l_game_setmaxwantedlevel(lua_State *L)
{
	CWanted::SetMaximumWantedLevel((int32)luaL_checkinteger(L, 1));
	return 0;
}

// 497 SAVE_VAR_INT and 498 SAVE_VAR_FLOAT: the opcode table gives these no
// arguments and the byte code has no case for them - there is no variable to
// name, so neither can save anything. The scripts that persist state do it
// through the save game, not here.
static int
l_script_savevarint(lua_State *L)
{
	(void)L;
	return 0;
}

static int
l_script_savevarfloat(lua_State *L)
{
	(void)L;
	return 0;
}

// 499 IS_CAR_IN_AIR_PROPER: no wheel of the car on the ground, the collision
// records of the frame rather than the car's own "in air" flag. The command sat
// in the 400 block, which the old dispatcher never reached for a command of the
// 500s; the body is ported here because this file lost it, and the module name
// is the one the 500 block's wrapper calls.
static int
l_vehicles_isinairproper(lua_State *L)
{
	CVehicle *vehicle = VehicleAt(L, 1);
	if(!vehicle->IsCar())
		return luaL_error(L, "vehicles.isInAirProper: %d is not a car",
		                  (int32)luaL_checkinteger(L, 1));
	CAutomobile *car = (CAutomobile*)vehicle;
	lua_pushboolean(L, car->GetAllWheelsOffGround());
	return 1;
}

// ------------------------------------------------------------- registration

void
OpenCmdExports1(lua_State *L)
{
	// 300..310
	AddCmdExport(L, "peds", "setInvincible", l_peds_setinvincible);
	AddCmdExport(L, "player", "setInvincible", l_player_setinvincible);
	AddCmdExport(L, "peds", "setGraphicType", l_peds_setgraphictype);
	AddCmdExport(L, "player", "setGraphicType", l_player_setgraphictype);
	AddCmdExport(L, "player", "hasBeenArrested", l_player_hasbeenarrested);
	AddCmdExport(L, "peds", "stopDriving", l_peds_stopdriving);
	AddCmdExport(L, "peds", "kill", l_peds_kill);
	AddCmdExport(L, "peds", "setFavouriteCarModel", l_peds_setfavouritecarmodel);
	AddCmdExport(L, "peds", "setOccupation", l_peds_setoccupation);
	AddCmdExport(L, "vehicles", "changeLock", l_vehicles_changelock);
	AddCmdExport(L, "camera", "shakeWithPoint", l_camera_shakewithpoint);

	// 311
	AddCmdExport(L, "vehicles", "isModel", l_vehicles_ismodel);

	// 312..322
	AddCmdExport(L, "vehicles", "isRemap", l_vehicles_isremap);
	AddCmdExport(L, "vehicles", "hasJustSunk", l_vehicles_hasjustsunk);
	AddCmdExport(L, "vehicles", "setNoCollide", l_vehicles_setnocollide);
	AddCmdExport(L, "vehicles", "isDeadInArea2d", l_vehicles_isdeadinarea2d);
	AddCmdExport(L, "vehicles", "isDeadInArea3d", l_vehicles_isdeadinarea3d);
	AddCmdExport(L, "fx", "isTrailerAttached", l_fx_istrailerattached);
	AddCmdExport(L, "vehicles", "isOnTrailer", l_vehicles_isontrailer);
	AddCmdExport(L, "vehicles", "hasGotWeapon", l_vehicles_hasgotweapon);
	AddCmdExport(L, "script", "park", l_script_park);
	AddCmdExport(L, "script", "hasParkFinished", l_script_hasparkfinished);
	AddCmdExport(L, "script", "killAllPassengers", l_script_killallpassengers);

	// 323..330
	AddCmdExport(L, "vehicles", "setBulletproof", l_vehicles_setbulletproof);
	AddCmdExport(L, "vehicles", "setFlameproof", l_vehicles_setflameproof);
	AddCmdExport(L, "vehicles", "setRocketproof", l_vehicles_setrocketproof);
	AddCmdExport(L, "script", "isCarbombActive", l_script_iscarbombactive);
	AddCmdExport(L, "vehicles", "giveAlarm", l_vehicles_givealarm);
	AddCmdExport(L, "vehicles", "putOnTrailer", l_vehicles_putontrailer);
	AddCmdExport(L, "vehicles", "isCrushed", l_vehicles_iscrushed);

	// 331, 332
	AddCmdExport(L, "vehicles", "createGenerator", l_vehicles_creategenerator);
	AddCmdExport(L, "vehicles", "switchGenerator", l_vehicles_switchgenerator);

	// 333
	AddCmdExport(L, "messages", "addPager", l_messages_addpager);

	// 334, 335
	AddCmdExport(L, "game", "displayOnscreenTimer", l_game_displayonscreentimer);
	AddCmdExport(L, "game", "clearOnscreenTimer", l_game_clearonscreentimer);

	// 336, 337
	AddCmdExport(L, "script", "displayOnscreenCounter", l_script_displayonscreencounter);
	AddCmdExport(L, "script", "clearOnscreenCounter", l_script_clearonscreencounter);

	// 338, 339, 340
	AddCmdExport(L, "vehicles", "setZoneInfo", l_vehicles_setzoneinfo);
	AddCmdExport(L, "peds", "isInGangZone", l_peds_isingangzone);
	AddCmdExport(L, "peds", "isInZone", l_peds_isinzone);

	// 341, 342
	AddCmdExport(L, "vehicles", "setDensity", l_vehicles_setdensity);
	AddCmdExport(L, "peds", "setDensity", l_peds_setdensity);

	// 343, 344, 345, 346
	AddCmdExport(L, "player", "pointCamera", l_player_pointcamera);
	AddCmdExport(L, "vehicles", "pointCamera", l_vehicles_pointcamera);
	AddCmdExport(L, "peds", "pointCamera", l_peds_pointcamera);
	AddCmdExport(L, "camera", "restore", l_camera_restore);

	// 347, 348
	AddCmdExport(L, "input", "shakePad", l_input_shakepad);
	AddCmdExport(L, "peds", "setZoneInfo", l_peds_setzoneinfo);

	// 349, 350, 351, 352
	AddCmdExport(L, "script", "setTimeScale", l_script_settimescale);
	AddCmdExport(L, "vehicles", "isInAir", l_vehicles_isinair);
	AddCmdExport(L, "camera", "setFixedPosition", l_camera_setfixedposition);
	AddCmdExport(L, "camera", "pointAtPoint", l_camera_pointatpoint);

	// 353, 354, 355, 357, 358, 359, 360
	AddCmdExport(L, "radar", "addForCarOld", l_radar_addforcarold);
	AddCmdExport(L, "radar", "addForCharOld", l_radar_addforcharold);
	AddCmdExport(L, "radar", "addForObjectOld", l_radar_addforobjectold);
	AddCmdExport(L, "radar", "changeColour", l_radar_changecolour);
	AddCmdExport(L, "radar", "dim", l_radar_dim);
	AddCmdExport(L, "radar", "addForCoordOld", l_radar_addforcoordold);
	AddCmdExport(L, "radar", "changeScale", l_radar_changescale);

	// 361, 362, 363
	AddCmdExport(L, "script", "setFadingColour", l_script_setfadingcolour);
	AddCmdExport(L, "cutscene", "doFade", l_cutscene_dofade);
	AddCmdExport(L, "stats", "getFadingStatus", l_stats_getfadingstatus);

	// 364, 365, 366
	AddCmdExport(L, "script", "addHospitalRestart", l_script_addhospitalrestart);
	AddCmdExport(L, "script", "addPoliceRestart", l_script_addpolicerestart);
	AddCmdExport(L, "script", "overrideNextRestart", l_script_overridenextrestart);

	// 367
	AddCmdExport(L, "fx", "drawShadow", l_fx_drawshadow);

	// 368, 369, 370, 371, 372, 373, 374, 375
	AddCmdExport(L, "player", "getHeading", l_player_getheading);
	AddCmdExport(L, "player", "setHeading", l_player_setheading);
	AddCmdExport(L, "peds", "getHeading", l_peds_getheading);
	AddCmdExport(L, "peds", "setHeading", l_peds_setheading);
	AddCmdExport(L, "vehicles", "getHeading", l_vehicles_getheading);
	AddCmdExport(L, "vehicles", "setHeading", l_vehicles_setheading);
	AddCmdExport(L, "objects", "getHeading", l_objects_getheading);
	AddCmdExport(L, "objects", "setHeading", l_objects_setheading);

	// 376, 377
	AddCmdExport(L, "objects", "isPlayerTouching", l_objects_isplayertouching);
	AddCmdExport(L, "objects", "isCharTouching", l_objects_ischartouching);

	// 378, 379, 380
	AddCmdExport(L, "player", "setAmmo", l_player_setammo);
	AddCmdExport(L, "peds", "setAmmo", l_peds_setammo);
	AddCmdExport(L, "vehicles", "setAmmo", l_vehicles_setammo);

	// 381, 382, 383
	AddCmdExport(L, "camera", "loadSpline", l_camera_loadspline);
	AddCmdExport(L, "camera", "moveAlongSpline", l_camera_movealongspline);
	AddCmdExport(L, "camera", "getPositionAlongSpline", l_camera_getpositionalongspline);

	// 384, 385, 386
	AddCmdExport(L, "script", "declareMissionFlag", l_script_declaremissionflag);
	AddCmdExport(L, "script", "declareMissionFlagForContact", l_script_declaremissionflagforcontact);
	AddCmdExport(L, "script", "declareBaseBriefIdForContact", l_script_declarebasebriefid);

	// 387, 388, 389
	AddCmdExport(L, "player", "isHealthGreater", l_player_ishealthgreater);
	AddCmdExport(L, "peds", "isHealthGreater", l_peds_ishealthgreater);
	AddCmdExport(L, "vehicles", "isHealthGreater", l_vehicles_ishealthgreater);

	// 390, 391, 392, 393, 394, 395
	AddCmdExport(L, "radar", "addForCar", l_radar_addforcar);
	AddCmdExport(L, "radar", "addForChar", l_radar_addforchar);
	AddCmdExport(L, "radar", "addForObject", l_radar_addforobject);
	AddCmdExport(L, "radar", "addForContactPoint", l_radar_addforcontactpoint);
	AddCmdExport(L, "radar", "addForCoord", l_radar_addforcoord);
	AddCmdExport(L, "radar", "changeDisplay", l_radar_changedisplay);

	// 396, 397, 398
	AddCmdExport(L, "audio", "addOneOff", l_audio_addoneoff);
	AddCmdExport(L, "audio", "addContinuous", l_audio_addcontinuous);
	AddCmdExport(L, "audio", "remove", l_audio_remove);

	// 399, 400, 401
	AddCmdExport(L, "vehicles", "isStuckOnRoof", l_vehicles_isstuckonroof);
	AddCmdExport(L, "vehicles", "addUpsidedownCheck", l_vehicles_addupsidedowncheck);
	AddCmdExport(L, "vehicles", "removeUpsidedownCheck", l_vehicles_removeupsidedowncheck);

	// 402, 403, 404
	AddCmdExport(L, "peds", "setObjWaitOnFoot", l_peds_setobjwaitonfoot);
	AddCmdExport(L, "peds", "setObjFleeOnFootTillSafe", l_peds_setobjfleeonfoottillsafe);
	AddCmdExport(L, "peds", "setObjGuardSpot", l_peds_setobjguardspot);

	// 405, 406
	AddCmdExport(L, "peds", "setObjGuardArea", l_peds_setobjguardarea);
	AddCmdExport(L, "peds", "setObjWaitInCar", l_peds_setobjwaitincar);

	// 407..416
	AddCmdExport(L, "player", "isInAreaOnFoot2d", l_player_isinareaonfoot2d);
	AddCmdExport(L, "player", "isInAreaInCar2d", l_player_isinareaincar2d);
	AddCmdExport(L, "player", "isStoppedInArea2d", l_player_isstoppedinarea2d);
	AddCmdExport(L, "player", "isStoppedInAreaOnFoot2d", l_player_isstoppedinareaonfoot2d);
	AddCmdExport(L, "player", "isStoppedInAreaInCar2d", l_player_isstoppedinareaincar2d);
	AddCmdExport(L, "player", "isInAreaOnFoot3d", l_player_isinareaonfoot3d);
	AddCmdExport(L, "player", "isInAreaInCar3d", l_player_isinareaincar3d);
	AddCmdExport(L, "player", "isStoppedInArea3d", l_player_isstoppedinarea3d);
	AddCmdExport(L, "player", "isStoppedInAreaOnFoot3d", l_player_isstoppedinareaonfoot3d);
	AddCmdExport(L, "player", "isStoppedInAreaInCar3d", l_player_isstoppedinareaincar3d);

	// 417..426
	AddCmdExport(L, "peds", "isInAreaOnFoot2d", l_peds_isinareaonfoot2d);
	AddCmdExport(L, "peds", "isInAreaInCar2d", l_peds_isinareaincar2d);
	AddCmdExport(L, "peds", "isStoppedInArea2d", l_peds_isstoppedinarea2d);
	AddCmdExport(L, "peds", "isStoppedInAreaOnFoot2d", l_peds_isstoppedinareaonfoot2d);
	AddCmdExport(L, "peds", "isStoppedInAreaInCar2d", l_peds_isstoppedinareaincar2d);
	AddCmdExport(L, "peds", "isInAreaOnFoot3d", l_peds_isinareaonfoot3d);
	AddCmdExport(L, "peds", "isInAreaInCar3d", l_peds_isinareaincar3d);
	AddCmdExport(L, "peds", "isStoppedInArea3d", l_peds_isstoppedinarea3d);
	AddCmdExport(L, "peds", "isStoppedInAreaOnFoot3d", l_peds_isstoppedinareaonfoot3d);
	AddCmdExport(L, "peds", "isStoppedInAreaInCar3d", l_peds_isstoppedinareaincar3d);

	// 427, 428
	AddCmdExport(L, "vehicles", "isStoppedInArea2d", l_vehicles_isstoppedinarea2d);
	AddCmdExport(L, "vehicles", "isStoppedInArea3d", l_vehicles_isstoppedinarea3d);

	// 429, 430, 431, 432
	AddCmdExport(L, "vehicles", "locate2d", l_vehicles_locate2d);
	AddCmdExport(L, "vehicles", "locateStopped2d", l_vehicles_locatestopped2d);
	AddCmdExport(L, "vehicles", "locate3d", l_vehicles_locate3d);
	AddCmdExport(L, "vehicles", "locateStopped3d", l_vehicles_locatestopped3d);

	// 433, 436
	AddCmdExport(L, "player", "giveWeapon", l_player_giveweapon);
	AddCmdExport(L, "player", "setControl", l_player_setcontrol);

	// 435, 442
	AddCmdExport(L, "vehicles", "giveWeapon", l_vehicles_giveweapon);
	AddCmdExport(L, "vehicles", "setCurrentWeapon", l_vehicles_setcurrentweapon);

	// 437, 438, 439
	AddCmdExport(L, "clock", "forceWeather", l_clock_forceweather);
	AddCmdExport(L, "clock", "forceWeatherNow", l_clock_forceweathernow);
	AddCmdExport(L, "clock", "releaseWeather", l_clock_releaseweather);

	// 440, 441
	AddCmdExport(L, "player", "setCurrentWeapon", l_player_setcurrentweapon);
	AddCmdExport(L, "peds", "setCurrentWeapon", l_peds_setcurrentweapon);

	// 443, 444
	AddCmdExport(L, "objects", "getCoordinates", l_objects_getcoordinates);
	AddCmdExport(L, "objects", "setCoordinates", l_objects_setcoordinates);

	// 445
	AddCmdExport(L, "game", "getGameTimer", l_game_getgametimer);

	// 446, 447, 448
	AddCmdExport(L, "peds", "turnToFaceCoord", l_peds_turntofacecoord);
	AddCmdExport(L, "player", "turnToFaceCoord", l_player_turntofacecoord);
	AddCmdExport(L, "game", "storeWantedLevel", l_game_storewantedlevel);

	// 450, 451, 452, 453, 454, 455
	AddCmdExport(L, "peds", "markAsNoLongerNeeded", l_peds_markasnolongerneeded);
	AddCmdExport(L, "vehicles", "markAsNoLongerNeeded", l_vehicles_markasnolongerneeded);
	AddCmdExport(L, "objects", "markAsNoLongerNeeded", l_objects_markasnolongerneeded);
	AddCmdExport(L, "peds", "dontRemove", l_peds_dontremove);
	AddCmdExport(L, "vehicles", "dontRemove", l_vehicles_dontremove);
	AddCmdExport(L, "objects", "dontRemove", l_objects_dontremove);

	// 456
	AddCmdExport(L, "peds", "createAsPassenger", l_peds_createaspassenger);

	// 457, 458, 459, 460, 461, 462, 463, 464, 465, 466
	AddCmdExport(L, "peds", "setObjKillOnFoot", l_peds_setobjkillonfoot);
	AddCmdExport(L, "player", "setCharObjKillOnFoot", l_player_setcharobjkillonfoot);
	AddCmdExport(L, "peds", "setObjKillAnyMeans", l_peds_setobjkillanymeans);
	AddCmdExport(L, "player", "setCharObjKillAnyMeans", l_player_setcharobjkillanymeans);
	AddCmdExport(L, "peds", "setCharObjFleeCharOnFootTillSafe", l_peds_setcharobjfleeonfoottillsafe);
	AddCmdExport(L, "player", "setCharObjFleeOnFootTillSafe", l_player_setcharobjfleeonfoottillsafe);
	AddCmdExport(L, "peds", "setObjFleeOnFootAlways", l_peds_setobjfleeonfootalways);
	AddCmdExport(L, "player", "setCharObjFleeOnFootAlways", l_player_setcharobjfleeonfootalways);
	AddCmdExport(L, "peds", "setObjGotoOnFoot", l_peds_setobjgotoonfoot);
	AddCmdExport(L, "player", "setCharObjGotoOnFoot", l_player_setcharobjgotoonfoot);

	// 467, 468, 469
	AddCmdExport(L, "peds", "setObjLeaveCar", l_peds_setobjleavecar);
	AddCmdExport(L, "peds", "setObjEnterCarAsPassenger", l_peds_setobjentercaraspassenger);
	AddCmdExport(L, "peds", "setObjEnterCarAsDriver", l_peds_setobjentercarasdriver);

	// 470, 471, 472, 473
	AddCmdExport(L, "peds", "setObjFollowCarInCar", l_peds_setobjfollowcarincar);
	AddCmdExport(L, "objects", "setCharObjFireAtFromVehicle", l_objects_setcharobjfireatfromvehicle);
	AddCmdExport(L, "objects", "setCharObjDestroy", l_objects_setcharobjdestroy);
	AddCmdExport(L, "peds", "setObjDestroyCar", l_peds_setobjdestroycar);

	// 474, 475, 476, 477
	AddCmdExport(L, "peds", "setObjGotoAreaOnFoot", l_peds_setobjgotoareaonfoot);
	AddCmdExport(L, "peds", "setObjGotoAreaInCar", l_peds_setobjgotoareaincar);
	AddCmdExport(L, "peds", "setObjFollowCarOnFootWithOffset", l_peds_setobjfollowcaronfootwithoffset);
	AddCmdExport(L, "peds", "setObjGuardAttack", l_peds_setobjguardattack);

	// 478, 479, 480, 481, 482
	AddCmdExport(L, "peds", "setAsLeader", l_peds_setasleader);
	AddCmdExport(L, "player", "setAsLeader", l_player_setasleader);
	AddCmdExport(L, "script", "leaveGroup", l_script_leavegroup);
	AddCmdExport(L, "peds", "setObjFollowRoute", l_peds_setobjfollowroute);
	AddCmdExport(L, "script", "addRoutePoint", l_script_addroutepoint);

	// 483, 485, 486
	AddCmdExport(L, "messages", "printWithNumberBig", l_messages_printwithnumberbig);
	AddCmdExport(L, "messages", "printWithNumberNow", l_messages_printwithnumbernow);
	AddCmdExport(L, "messages", "printWithNumberSoon", l_messages_printwithnumbersoon);

	// 487, 488, 489, 490
	AddCmdExport(L, "script", "switchRoads", l_script_switchroads);
	AddCmdExport(L, "script", "switchRoadsOff", l_script_switchroadsoff);
	AddCmdExport(L, "script", "getNumberOfPassengers", l_script_getnumberofpassengers);
	AddCmdExport(L, "script", "getMaximumNumberOfPassengers", l_script_getmaximumnumberofpassengers);

	// 493, 494, 495, 496
	AddCmdExport(L, "peds", "clearThreatSearch", l_peds_clearthreatsearch);
	AddCmdExport(L, "script", "activateCrane", l_script_activatecrane);
	AddCmdExport(L, "script", "deactivateCrane", l_script_deactivatecrane);
	AddCmdExport(L, "game", "setMaxWantedLevel", l_game_setmaxwantedlevel);

	// 497, 498
	AddCmdExport(L, "script", "saveVarInt", l_script_savevarint);
	AddCmdExport(L, "script", "saveVarFloat", l_script_savevarfloat);

	// 499, the one case Script2 kept for the 500 block
	AddCmdExport(L, "vehicles", "isInAirProper", l_vehicles_isinairproper);
}

