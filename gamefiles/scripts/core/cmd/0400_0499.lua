-- Cmd: opcodes 400..499, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0400_0499.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
-- What is still a module call in this block, and why:
--
--   * The objective commands, the SET_CHAR_OBJ_* family (FOLLOW_ROUTE
--     included), SET_CHAR_AS_LEADER and SET_PLAYER_AS_LEADER: one
--     CPed::SetObjective with an eObjective and the ped, car or object it acts
--     on, with the bScriptObjectiveCompleted reset in front of it. It is the
--     ped's state machine, not a field, and the object API has no method for
--     it. LEAVE_GROUP is ClearLeader, and that is not in the API either.
--   * The weapons: GIVE_WEAPON_TO_PLAYER, GIVE_WEAPON_TO_CHAR,
--     SET_CURRENT_PLAYER_WEAPON and SET_CURRENT_CHAR_WEAPON. Giving one is
--     GiveWeapon plus the slot it landed in, and a ped sitting in a car has the
--     weapon's model taken off him again; the object API has neither.
--   * The engine state that no method reaches: the player's safety and controls
--     (SET_PLAYER_CONTROL, CPlayerInfo::MakePlayerSafe, and the "serg1" script
--     name that also clears the player's follow path), the threat search
--     (CLEAR_CHAR_THREAT_SEARCH, a ped's m_fearFlags), the weather that is
--     forced or released rather than set (FORCE_WEATHER, RELEASE_WEATHER), the
--     maximum wanted level, the car density and mass
--     (SET_CAR_DENSITY_MULTIPLIER, SET_CAR_HEAVY), the passenger counts, the
--     game clock (GET_GAME_TIMER is CTimer, not CClock), the roads and the
--     cranes (ThePaths, CCranes), the route nodes, the seat
--     CREATE_CHAR_AS_PASSENGER takes, and an object's own position
--     (GET_OBJECT_COORDINATES, SET_OBJECT_COORDINATES: the object API has
--     create, remove and list only).
--   * The "stopped" tests: IsVehicleStopped reads the car's
--     m_fDistanceTravelled, and IsPedStopped the ped's move state, whether it
--     is standing and the run-stop and jump animations. That is IS_CAR_STOPPED,
--     IS_CAR_STOPPED_IN_AREA_2D and _3D, LOCATE_STOPPED_CAR_2D and _3D, and the
--     six IS_CHAR_STOPPED_IN_AREA_*.
--   * The ten IS_PLAYER_* area tests: the box is arithmetic, but "on foot" or
--     "in a car" asks about player N's ped and the API only hands out its
--     position (player.coords). game.player() is the ped in focus, which with
--     NUMPLAYERS 1 is that ped today, but it is not what the index names.
--   * TURN_CHAR_TO_FACE_COORD and TURN_PLAYER_TO_FACE_COORD: the heading is
--     CGeneral::GetATanOfXY, an approximation table rather than atan2.
--   * MARK_CHAR/CAR/OBJECT_AS_NO_LONGER_NEEDED and the three DONT_REMOVE_*:
--     CleanUpThisPed, CleanUpThisVehicle and CleanUpThisObject change the
--     created-by field, the mission ped, random car and temp object counters,
--     and the state of a fleeing ped. The DONT_REMOVE_* also take the entity
--     off CTheScripts::MissionCleanUp's own list, which collision streaming
--     reads every frame; missions.untrack is only the Lua half of that list.
--   * PRINT_WITH_NUMBER_NOW: AddMessageJumpQWithNumber has no messages method.
--     printWithNumber is the queued one, which is PRINT_WITH_NUMBER.
--   * The commands whose case in ProcessCommands400To499 is commented out, so
--     the engine already did nothing: SET_CHAR_OBJ_GUARD_AREA,
--     SET_CHAR_OBJ_WAIT_IN_CAR, GIVE_WEAPON_TO_CAR, SET_CURRENT_CAR_WEAPON,
--     SET_CHAR_OBJ_FLEE_CHAR_ON_FOOT_TILL_SAFE, SET_CHAR_OBJ_FOLLOW_CAR_IN_CAR,
--     SET_CHAR_OBJ_FIRE_AT_OBJECT_FROM_VEHICLE, SET_CHAR_OBJ_GOTO_AREA_ON_FOOT,
--     SET_CHAR_OBJ_GOTO_AREA_IN_CAR,
--     SET_CHAR_OBJ_FOLLOW_CAR_ON_FOOT_WITH_OFFSET, SET_CHAR_OBJ_GUARD_ATTACK,
--     PRINT_WITH_NUMBER_SOON, ACTIVATE_CRANE, DEACTIVATE_CRANE, SAVE_VAR_INT
--     and SAVE_VAR_FLOAT. An empty Lua function would make that permanent, so
--     they keep the generated wrapper.
--   * IS_CAR_STUCK_ON_ROOF, ADD_UPSIDEDOWN_CAR_CHECK and
--     REMOVE_UPSIDEDOWN_CAR_CHECK have no case in the C++ switch at all, and
--     core/cmd.lua already writes the three from core/vehiclechecks.lua.

-- The area commands take a box as two corners in either order, and either pair
-- may be given the wrong way round.
local function swapPair(inf, sup)
    if inf > sup then
        return sup, inf
    end
    return inf, sup
end

-- The corners arrive as infX, infY, infZ, supX, supY, supZ: the z of the lower
-- one before the x of the upper one, not a corner each.
local function inArea2D(p, infX, infY, supX, supY)
    infX, supX = swapPair(infX, supX)
    infY, supY = swapPair(infY, supY)
    return infX <= p.x and supX >= p.x and infY <= p.y and supY >= p.y
end

local function inArea3D(p, infX, infY, infZ, supX, supY, supZ)
    infZ, supZ = swapPair(infZ, supZ)
    return inArea2D(p, infX, infY, supX, supY) and infZ <= p.z and supZ >= p.z
end

-- What a character area command tests is the character's own position, or the
-- car's while he is sitting in one: CPed::InVehicle is bInVehicle with a car to
-- point at, which is what the object API's isInVehicle and getVehicle say.
local function pedPosition(ped)
    if ped:isInVehicle() then
        local car = ped:getVehicle()
        if car ~= nil then
            return car:getPosition()
        end
    end
    return ped:getPosition()
end

-- 418, 419, 423, 424 IS_CHAR_IN_AREA_*: the box, then whether he is on foot or
-- in the car. The last argument of each is the byte code's debug flag, which
-- only asked the script debugger to highlight the area, so it is not read.
function cmd.IS_CHAR_IN_AREA_ON_FOOT_2D(handle, infX, infY, supX, supY)
    local ped = game.ped(handle)
    if not inArea2D(pedPosition(ped), infX, infY, supX, supY) then
        return false
    end
    return not ped:isInVehicle()
end
cmd.ported.IS_CHAR_IN_AREA_ON_FOOT_2D = true

function cmd.IS_CHAR_IN_AREA_IN_CAR_2D(handle, infX, infY, supX, supY)
    local ped = game.ped(handle)
    if not inArea2D(pedPosition(ped), infX, infY, supX, supY) then
        return false
    end
    return ped:isInVehicle()
end
cmd.ported.IS_CHAR_IN_AREA_IN_CAR_2D = true

function cmd.IS_CHAR_IN_AREA_ON_FOOT_3D(handle, infX, infY, infZ, supX, supY, supZ)
    local ped = game.ped(handle)
    if not inArea3D(pedPosition(ped), infX, infY, infZ, supX, supY, supZ) then
        return false
    end
    return not ped:isInVehicle()
end
cmd.ported.IS_CHAR_IN_AREA_ON_FOOT_3D = true

function cmd.IS_CHAR_IN_AREA_IN_CAR_3D(handle, infX, infY, infZ, supX, supY, supZ)
    local ped = game.ped(handle)
    if not inArea3D(pedPosition(ped), infX, infY, infZ, supX, supY, supZ) then
        return false
    end
    return ped:isInVehicle()
end
cmd.ported.IS_CHAR_IN_AREA_IN_CAR_3D = true

-- 430, 432 LOCATE_CAR_2D and LOCATE_CAR_3D: the same box around a car, written
-- as a centre and three half widths. These are not swapped when they are given
-- the wrong way round, so every comparison keeps the form the body had.
function cmd.LOCATE_CAR_2D(handle, x, y, dx, dy)
    local p = game.vehicle(handle):getPosition()
    return x - dx <= p.x and x + dx >= p.x and y - dy <= p.y and y + dy >= p.y
end
cmd.ported.LOCATE_CAR_2D = true

function cmd.LOCATE_CAR_3D(handle, x, y, z, dx, dy, dz)
    local p = game.vehicle(handle):getPosition()
    return x - dx <= p.x and x + dx >= p.x
        and y - dy <= p.y and y + dy >= p.y
        and z - dz <= p.z and z + dz >= p.z
end
cmd.ported.LOCATE_CAR_3D = true

-- 439 FORCE_WEATHER_NOW: the weather the game switches to at once, which is
-- game.weather with a type (CWeather::ForceWeatherNow, the same call).
function cmd.FORCE_WEATHER_NOW(newWeather)
    game.weather(newWeather)
end
cmd.ported.FORCE_WEATHER_NOW = true

-- 449 STORE_WANTED_LEVEL: the player's wanted level, which player.wanted reads
-- from the same CPlayerPed::m_pWanted the command did.
function cmd.STORE_WANTED_LEVEL(index)
    return player.wanted(index)
end
cmd.ported.STORE_WANTED_LEVEL = true

-- 484, 485 PRINT_WITH_NUMBER_BIG and PRINT_WITH_NUMBER: the arguments are the
-- byte code's own order, the number first and the position last, and the five
-- slots the text does not fill are -1, as the C++ body passed them (not the 0 a
-- left-out argument would get). The big form takes its style one lower, which
-- is PRINT_BIG's -1 in core/cmd.lua.
function cmd.PRINT_WITH_NUMBER_BIG(key, number, time, style)
    messages.printBigWithNumber(key, time, style - 1, number,
        -1, -1, -1, -1, -1)
end
cmd.ported.PRINT_WITH_NUMBER_BIG = true

function cmd.PRINT_WITH_NUMBER(key, number, time, pos)
    messages.printWithNumber(key, time, pos, number, -1, -1, -1, -1, -1)
end
cmd.ported.PRINT_WITH_NUMBER = true

return true
