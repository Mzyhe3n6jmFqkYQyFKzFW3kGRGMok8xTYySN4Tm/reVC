-- Cmd: the vehicles commands, written by hand.
--
-- A function here takes the name over from the opcode table in
-- core/cmd/builtin.lua and is loaded after it.

local common = require("core.cmd.common")
local modelArg = require("core.cmd.model")
local degrees, within2d, within3d = common.degrees, common.within2d, common.within3d
local vehiclechecks = require("core.vehiclechecks")

function cmd.GET_CAR_COORDINATES(handle)
    local car = game.vehicle(handle)
    if car == nil then return 0.0, 0.0, 0.0 end
    local p = car:getPosition()
    return p.x, p.y, p.z
end

function cmd.SET_CAR_COORDINATES(handle, x, y, z)
    local car = game.vehicle(handle)
    if car ~= nil then car:setPosition(x, y, z) end
end

function cmd.GET_CAR_HEADING(handle)
    local car = game.vehicle(handle)
    if car == nil then return 0.0 end
    return degrees(car:getHeading())
end

function cmd.SET_CAR_HEADING(handle, heading)
    local car = game.vehicle(handle)
    if car ~= nil then car:setHeading(math.rad(heading)) end
end

function cmd.GET_CAR_HEALTH(handle)
    local car = game.vehicle(handle)
    if car == nil then return 0 end
    return math.floor(car:getHealth())
end

function cmd.SET_CAR_HEALTH(handle, health)
    local car = game.vehicle(handle)
    if car ~= nil then car:setHealth(health) end
end

-- vehicles: create is the opcode's own setup (abandoned, locked, autopilot
-- cleared), and it returns the handle the byte code would have stored. The
-- model is a name by the time it gets there: modelArg is the translation of the
-- number the converted script passes.
function cmd.CREATE_CAR(model, x, y, z)
    return vehicles.create(modelArg.arg("CREATE_CAR", model), x, y, z)
end

function cmd.DELETE_CAR(handle)
    vehicles.remove(handle)
    missions.untrack(handle, "vehicle")
end

function cmd.ADD_STUCK_CAR_CHECK(handle, radius, time)
    vehiclechecks.addStuck(handle, radius, time)
end

function cmd.REMOVE_STUCK_CAR_CHECK(handle)
    vehiclechecks.removeStuck(handle)
end

function cmd.IS_CAR_STUCK(handle)
    return vehiclechecks.isStuck(handle)
end

function cmd.ADD_UPSIDEDOWN_CAR_CHECK(handle)
    vehiclechecks.addUpsideDown(handle)
end

function cmd.REMOVE_UPSIDEDOWN_CAR_CHECK(handle)
    vehiclechecks.removeUpsideDown(handle)
end

function cmd.IS_CAR_STUCK_ON_ROOF(handle)
    return vehiclechecks.isUpsideDownForAWhile(handle)
end

-- 176 IS_CAR_IN_AREA_2D: the box around the car's own position.
function cmd.IS_CAR_IN_AREA_2D(handle, x1, y1, x2, y2, debug)
    if debug and debug ~= 0 then
        return vehicles.isInArea2d(handle, x1, y1, x2, y2, debug)
    end
    local p = game.vehicle(handle):getPosition()
    return within2d(p.x, p.y, x1, y1, x2, y2)
end

-- 177 IS_CAR_IN_AREA_3D
function cmd.IS_CAR_IN_AREA_3D(handle, x1, y1, z1, x2, y2, z2, debug)
    if debug and debug ~= 0 then
        return vehicles.isInArea3d(handle, x1, y1, z1, x2, y2, z2, debug)
    end
    local p = game.vehicle(handle):getPosition()
    return within3d(p.x, p.y, p.z, x1, y1, z1, x2, y2, z2)
end

-- 312 IS_CAR_MODEL: the car's model against the model the script named. The car
-- answers with the slot it lives in now, so the script's number is resolved
-- first (modelArg.slot) and the two are compared as slots.
function cmd.IS_CAR_MODEL(handle, model)
    local car = game.vehicle(handle)
    if car == nil then return false end
    return car:model() == modelArg.slot(model)
end

-- 390 IS_CAR_HEALTH_GREATER: the same question about a car.
function cmd.IS_CAR_HEALTH_GREATER(handle, health)
    local car = game.vehicle(handle)
    if car == nil then return false end
    return car:getHealth() > health
end

-- 430, 432 LOCATE_CAR_2D and LOCATE_CAR_3D: the same box around a car, written
-- as a centre and three half widths. These are not swapped when they are given
-- the wrong way round, so every comparison keeps the form the body had.
function cmd.LOCATE_CAR_2D(handle, x, y, dx, dy)
    local p = game.vehicle(handle):getPosition()
    return x - dx <= p.x and x + dx >= p.x and y - dy <= p.y and y + dy >= p.y
end

function cmd.LOCATE_CAR_3D(handle, x, y, z, dx, dy, dz)
    local p = game.vehicle(handle):getPosition()
    return x - dx <= p.x and x + dx >= p.x
        and y - dy <= p.y and y + dy >= p.y
        and z - dz <= p.z and z + dz >= p.z
end

-- What is still a module call is the rest of the block, for one of three
-- reasons.
--
-- The command is a question about engine state Lua cannot reach, so the module
-- method (which is the C++ body) is the only way to ask: IS_CAR_IN_AIR_PROPER
-- (m_nCollisionRecords), GET_PLAYER_CHAR, CANCEL_OVERRIDE_RESTART,
-- SET_POLICE_IGNORE_PLAYER, START_KILL_FRENZY, READ_KILL_FRENZY_STATUS, the
-- twelve LOCATE_*_CAR_* (the engine's own search around a car),
-- GENERATE_RANDOM_FLOAT_IN_RANGE and GENERATE_RANDOM_INT_IN_RANGE (CGeneral's
-- stream, its float arithmetic and MYRAND_MAX+1, which is a build-time
-- constant), LOCK_CAR_DOORS (m_nDoorLock, not the object API's locked flag),
-- EXPLODE_CAR, ADD_EXPLOSION (and its SIMPLER_MISSIONS branch), the three
-- TURN_*_TO_FACE_* (CGeneral::GetATanOfXY is an approximation table, not
-- atan2), SET_CHAR_OBJ_GOTO_COORD_ON_FOOT, SET_CHAR_OBJ_RUN_TO_COORD,
-- SET_TAXI_LIGHTS, SET_GARAGE, SET_TARGET_CAR_FOR_MISSION_GARAGE,
-- IS_CAR_IN_MISSION_GARAGE, APPLY_BRAKES_TO_PLAYERS_CAR (a pad field),
-- SET_PLAYER_HEALTH and GET_PLAYER_HEALTH (the player's own ped and its maximum
-- health), SWITCH_PED_ROADS_ON, SWITCH_PED_ROADS_OFF, the CHAR_LOOK and
-- STOP_LOOKING family, SET_GANG_PED_MODELS, SET_GANG_CAR_MODEL,
-- SET_GANG_WEAPONS, LOAD_SPECIAL_CHARACTER, HAS_SPECIAL_CHARACTER_LOADED,
-- IS_PLAYER_IN_REMOTE_MODE, SET_CHAR_PERSONALITY, SET_CUTSCENE_OFFSET,
-- SET_ANIM_GROUP_FOR_CHAR, GRAB_PHONE, TURN_PHONE_OFF, DRAW_CORONA, DRAW_LIGHT
-- and IS_PLAYER_PLAYING.
--
-- The command's case in the C++ switch is commented out, so it already does
-- nothing through the default branch and a Lua body would have to invent
-- behaviour: ADD_PAGER_MESSAGE_WITH_NUMBER, PRINT_WITH_NUMBER_BIG_Q,
-- SET_GARAGE_WITH_CAR_MODEL, SET_FREE_BOMBS, SET_POWERPOINT,
-- SET_ALL_TAXI_LIGHTS, IS_CAR_ARMED_WITH_ANY_BOMB, IS_CAR_ARMED_WITH_BOMB,
-- SET_CHAR_OBJ_GOTO_COORD_IN_CAR, SET_CHAR_OBJ_RUN_TO_AREA,
-- IS_PLAYER_TOUCHING_OBJECT_ON_FOOT, IS_CHAR_TOUCHING_OBJECT_ON_FOOT,
-- FLASH_CAR, FLASH_CHAR, FLASH_OBJECT, SWITCH_HELICOPTER, SET_GANG_ATTITUDE,
-- SET_GANG_GANG_ATTITUDE, SET_GANG_PLAYER_ATTITUDE, SET_ANIM_GROUP_FOR_PLAYER,
-- SET_REPEATED_PHONE_MESSAGE, SET_PHONE_MESSAGE, HAS_PHONE_DISPLAYED_MESSAGE,
-- STORE_WEATHER, RESTORE_WEATHER and RESTART_CRITICAL_MISSION.
--
-- The command is already written in core/cmd, so it is not repeated here:
-- REQUEST_MODEL, HAS_MODEL_LOADED, MARK_MODEL_AS_NO_LONGER_NEEDED,
-- CREATE_PICKUP, HAS_PICKUP_BEEN_COLLECTED, REMOVE_PICKUP, SET_CHAR_HEALTH,
-- SET_CAR_HEALTH, GET_CHAR_HEALTH, GET_CAR_HEALTH, STORE_CLOCK and
-- RESTORE_CLOCK.

-- 501 IS_CAR_UPSIDEDOWN: the car's own up vector, which is the one the C++ read.
-- A handle that no longer names a car raises a Lua error here, where the
-- opcode's script_assert fired on it; every object call in cmd has that shape.
function cmd.IS_CAR_UPSIDEDOWN(handle)
    return game.vehicle(handle):getUp().z <= -0.97
end

-- 526 IS_CAR_UPRIGHT: the same up vector, the other side of zero.
function cmd.IS_CAR_UPRIGHT(handle)
    return game.vehicle(handle):getUp().z >= 0.0
end

-- 554 CHANGE_CAR_COLOUR: both colours at once, through the object API. The
-- opcode only printed a warning for a value of 256 or more and then stored the
-- byte, which is what the setter's cast does too.
function cmd.CHANGE_CAR_COLOUR(handle, first, second)
    game.vehicle(handle):setColour(first, second)
end

-- 740 GET_CAR_SPEED: CPhysical::GetSpeed plus the move friction, in metres per
-- second. The generated name for it is vehicles.getSpeed, which is already the
-- car's velocity vector, so the command is getSpeedMps on the module and the
-- name is pointed at it here.
function cmd.GET_CAR_SPEED(handle)
    return vehicles.getSpeedMps(handle)
end

-- The two colours the car was painted. The byte code wrote them into two
-- result slots; the car already carries both, so they come out together.
function cmd.GET_CAR_COLOURS(handle)
    return game.vehicle(handle):getColour()
end

-- The model the car carries. It is the engine's model index, the same number
-- the opcode stored, and the script's own id was resolved when it was made.
function cmd.GET_CAR_MODEL(handle)
    return game.vehicle(handle):model()
end

-- 1133 GET_DRIVER_OF_CAR: the character in the driver's seat, as the handle
-- the command stored, or -1 for a car nobody drives. car:driver is the same
-- field (pDriver) and game.handle is the same pool index the body wrote.
function cmd.GET_DRIVER_OF_CAR(handle)
    local driver = game.vehicle(handle):driver()
    if driver == nil then
        return -1
    end
    return game.handle(driver)
end

-- 1413 IS_IN_CAR_FIRE_BUTTON_PRESSED: the pad's fire control while in a car,
-- which is the drive-by trigger. It takes no vehicle, so it belongs to input
-- and not to vehicles, and input.isCarGunFired is what it calls.
function cmd.IS_IN_CAR_FIRE_BUTTON_PRESSED()
    return input.isCarGunFired()
end
