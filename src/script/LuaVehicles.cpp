#include "common.h"

#include "Automobile.h"
#include "Bike.h"
#include "Boat.h"
#include "CarCtrl.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Pools.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "Streaming.h"
#include "World.h"
#include "Zones.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Vehicles: creating and removing one by handle, as Lua.
//
//   local handle = Vehicles.create(model, x, y, z)
//   Vehicles.remove(handle)
//
// create is the opcode's own setup: the right class for a boat, a bike or a
// car, on the ground when the z is a 2D position, abandoned and locked, and
// for the car and the bike the autopilot fields reset so it does not try to
// drive anywhere.

static CVector
Placement(lua_State *L, int first, CPhysical *thing)
{
	CVector pos;
	pos.x = (float)luaL_checknumber(L, first);
	pos.y = (float)luaL_checknumber(L, first + 1);
	pos.z = (float)luaL_checknumber(L, first + 2);
	if(pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	pos.z += thing->GetDistanceFromCentreOfMassToBaseOfModel();
	return pos;
}

static int
l_vehicles_create(lua_State *L)
{
	int32 model = CModelRegistry::ForScript((int32)luaL_checkinteger(L, 1));
	if(CModelInfo::GetModelInfo(model) == nil)
		return luaL_error(L, "Vehicles.create: %d is not a model", model);

	// The vehicle is built with its model right away (the clump is cloned into
	// it), so the model has to be there first. The byte code asked for it with
	// REQUEST_MODEL and the mission waited on HAS_MODEL_LOADED; here the create
	// is one call, and a model that is not loaded would build a vehicle with no
	// clump and fall over in SetupModelNodes.
	CStreaming::RequestModel(model, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_NOFADE | STREAMFLAGS_SCRIPTOWNED);
	CStreaming::LoadAllRequestedModels(false);
	if(!CStreaming::HasModelLoaded(model))
		return luaL_error(L, "Vehicles.create: model %d did not load", model);

	int32 handle;
	CVector placed;
	bool mission = CScriptThreads::CurrentIsMission();

	if(CModelInfo::IsBoatModel(model)){
		CBoat *boat = new CBoat(model, MISSION_VEHICLE);
		CVector pos = Placement(L, 2, boat);
		placed = pos;
		boat->SetPosition(pos);
		CTheScripts::ClearSpaceForMissionEntity(pos, boat);
		boat->SetStatus(STATUS_ABANDONED);
		boat->bIsLocked = true;
		boat->AutoPilot.m_nCarMission = MISSION_NONE;
		boat->AutoPilot.m_nTempAction = TEMPACT_NONE;
		boat->AutoPilot.m_nCruiseSpeed = boat->AutoPilot.m_fMaxTrafficSpeed = 20.0f;
		CWorld::Add(boat);
		handle = CPools::GetVehiclePool()->GetIndex(boat);
		if(mission)
			CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CAR);
	}else if(!CModelInfo::IsCarModel(model) && !CModelInfo::IsBikeModel(model)){
		// a model that is neither a car nor a bike would be built as the wrong
		// class and crash on its model info; say which one instead
		return luaL_error(L, "Vehicles.create: %d is not a vehicle model", model);
	}else{
		CVehicle *car;
		// A Lua script runs with the world already loaded, so the vehicle is
		// not held back waiting for its collision the way an SCM script's was
		// (that left it out of the moving list, and it never drove).
		if(!CModelInfo::IsBikeModel(model))
			car = new CAutomobile(model, MISSION_VEHICLE);
		else{
			car = new CBike(model, MISSION_VEHICLE);
			((CBike*)car)->bIsStanding = true;
		}

		CVector pos = Placement(L, 2, car);
		placed = pos;
		car->SetPosition(pos);
		CTheScripts::ClearSpaceForMissionEntity(pos, car);
		car->SetStatus(STATUS_ABANDONED);
		car->bIsLocked = true;
		CCarCtrl::JoinCarWithRoadSystem(car);
		car->AutoPilot.m_nCarMission = MISSION_NONE;
		car->AutoPilot.m_nTempAction = TEMPACT_NONE;
		car->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_STOP_FOR_CARS;
		car->AutoPilot.m_nCruiseSpeed = car->AutoPilot.m_fMaxTrafficSpeed = 9.0f;
		car->AutoPilot.m_nCurrentLane = car->AutoPilot.m_nNextLane = 0;
		car->bEngineOn = false;
		car->m_nZoneLevel = CTheZones::GetLevelFromPosition(&pos);
		car->bHasBeenOwnedByPlayer = true;
		CWorld::Add(car);
		handle = CPools::GetVehiclePool()->GetIndex(car);
		if(mission)
			CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CAR);
	}

	// One line per vehicle. A car that is not where the script put it, or that
	// cannot be seen, is otherwise only visible through the pool count.
	debug("vehicles: %s (%d)%s at %.2f %.2f %.2f, handle %d, loaded %d\n",
	      CModelInfo::GetModelInfo(model)->GetModelName(), model,
	      mission ? " (mission)" : "", placed.x, placed.y, placed.z, handle,
	      CStreaming::HasModelLoaded(model) ? 1 : 0);

	lua_pushinteger(L, handle);
	return 1;
}

static int
l_vehicles_remove(lua_State *L)
{
	CVehicle *car = CPools::GetVehiclePool()->GetAt((int32)luaL_checkinteger(L, 1));
	if(car != nil){
		CWorld::Remove(car);
		CWorld::RemoveReferencesToDeletedObject(car);
		delete car;
	}
	return 0;
}

void
OpenVehiclesAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "create",	l_vehicles_create },
		{ "remove",	l_vehicles_remove },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "vehicles");
}
