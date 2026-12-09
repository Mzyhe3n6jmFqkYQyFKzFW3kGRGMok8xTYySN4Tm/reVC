-- Cmd: the small helpers the hand-written command bodies share.
--
-- A body takes the ones it uses from here (see the top of core/cmd/<module>.lua).
-- Nothing else does: these are not part of the game's API.

local common = {}

-- Blips are the first ported group: radar does the work, and the two forms the
-- byte code has (a blip at a coordinate, a short range one) differ only in
-- which call is made.
-- A script says "put it on the ground" by passing a z under the map's limit;
-- the opcode asked the world for the ground height then. MAP_Z_LOW_LIMIT is
-- -100.0f in src/core/World.h.
local function blipZ(x, y, z)
    if z <= -100.0 then
        return game.world.groundZ(x, y)
    end
    return z
end

-- Headings: the byte code works in degrees, 0..360, and the object API works in
-- radians. The conversion lives here so the object API keeps one unit.
local function degrees(radians)
    local deg = math.deg(radians)
    if deg < 0.0 then deg = deg + 360.0 end
    if deg > 360.0 then deg = deg - 360.0 end
    return deg
end

-- Written out here:
--
--   152       GENERATE_RANDOM_FLOAT: the game's own float draw.
--   163, 164  IS_CHAR_IN_AREA_2D, IS_CHAR_IN_AREA_3D: the box test.
--   176, 177  IS_CAR_IN_AREA_2D, IS_CAR_IN_AREA_3D: the same for a car.
--   197, 198  RETURN_TRUE, RETURN_FALSE: the condition is true (or false).
--
-- Still a module call, and why:
--
--   100..152  the byte code's variable arithmetic. Their bodies are not in the
--             engine any more: they read the variable slots the interpreter
--             walked (GetPointerToScriptVariable), and that pointer was deleted
--             with the rest of the byte code. utils/scm2lua.py writes the
--             variable access as vars.int/setInt and Lua locals, so a converted
--             script reaches the engine for none of them; the generated name is
--             left alone rather than reimplemented with a guessed calling
--             convention. Note that the ones that do not name both sides
--             explicitly (SUB_*_LVAR_*, MULT_*_LVAR_*, DIV_*_LVAR_*, ABS_*,
--             CSET_*_LVAR_*) are also missing from the converter's ASSIGN table,
--             so an .scm that used one would call nothing that works today.
--   153       GENERATE_RANDOM_INT: its FIX_BUGS body is
--             CGeneral::GetRandomNumberInRange(0, 65535), which is not
--             game.randomInt() (that is the bare GetRandomNumber, 0..32767, the
--             unfixed body). Needs game.randomIntInRange(low, high).
--   154, 155, 160, 161, 165, 166, 170, 171
--             CREATE_CHAR, DELETE_CHAR, GET/SET_CHAR_COORDINATES, CREATE_CAR,
--             DELETE_CAR, GET/SET_CAR_COORDINATES: written in core/cmd.
--   156       CHAR_WANDER_DIR: ped->ClearAll() and SetWanderPath. Needs
--             peds.wanderPath(handle, path); the path is a node direction 0..7,
--             with 0..7 drawn at random when the argument is out of range.
--   157       CHAR_WANDER_RANGE: the case is commented out in the C++ switch, so
--             the command already answers nothing there and the default branch
--             asserts. An empty Lua function would make that permanent.
--   158       CHAR_FOLLOW_PATH: ClearAll, m_pathNodeTimer and SetFollowPath.
--             Needs peds.followPath(handle, x, y, z, radius, walkOrRun).
--   159       CHAR_SET_IDLE: the objective and bScriptObjectiveCompleted, which
--             the Lua ped does not have. The bridge of that name (peds.setIdle)
--             is the body.
--   162       IS_CHAR_STILL_ALIVE: commented out in the C++ switch; what it meant
--             was the ped state not being PED_DEAD/PED_DIE. Needs
--             peds.isDead(handle), which is opcode 280's body and not written.
--   167, 168  CAR_GOTO_COORDINATES, CAR_WANDER_RANDOMLY: CCarCtrl's road join
--             and the AutoPilot block. The bridge names (vehicles.gotoCoordinates,
--             vehicles.wanderRandomly) are those bodies.
--   169       CAR_SET_IDLE: AutoPilot.m_nCarMission, no object API for it.
--   172       IS_CAR_STILL_ALIVE: commented out in the C++ switch; what it meant
--             was the status not being STATUS_WRECKED and the car not being in
--             water. Needs vehicles.isDead(handle).
--   173..175  SET_CAR_CRUISE_SPEED, SET_CAR_DRIVING_STYLE, SET_CAR_MISSION: the
--             AutoPilot fields. The speed also clamps against
--             pHandling->Transmission.fMaxCruiseVelocity, which nothing in the
--             object API reads.
--   178..185  SPECIAL_0..7: script_assert(0) in the C++ switch, nothing to write.
--   186..188, 190..193
--             PRINT_BIG, PRINT, PRINT_NOW, CLEAR_PRINTS, GET/SET_TIME_OF_DAY,
--             GET_MINUTES_TO_TIME_OF_DAY: written in core/cmd.
--   189       PRINT_SOON: commented out in the C++ switch; CMessages has
--             AddMessageSoon and the messages module has no method for it.
--             Needs messages.printSoon(key, time, style).
--   194       IS_POINT_ON_SCREEN: TheCamera.IsSphereVisible, and a z under the
--             map floor means the ground height. Needs
--             camera.sphereVisible(x, y, z, radius).
--   195, 196  DEBUG_ON, DEBUG_OFF: CTheScripts::DbgFlag, which the engine clears
--             at the start of every frame. Needs game.setDebugDraw(on).
--   199       VAR_INT: a compiler marker, not a command; the C++ switch has no
--             case for it and neither does the table's runtime meaning.

-- CPhysical::IsWithinArea: the corners are swapped when the script gives them
-- the other way round, and the test is inclusive at both ends. This is the 3D
-- form; the 2D one is the same two numbers.
local function within2d(px, py, x1, y1, x2, y2)
    if x1 > x2 then x1, x2 = x2, x1 end
    if y1 > y2 then y1, y2 = y2, y1 end
    return x1 <= px and px <= x2 and y1 <= py and py <= y2
end

local function within3d(px, py, pz, x1, y1, z1, x2, y2, z2)
    if z1 > z2 then z1, z2 = z2, z1 end
    return within2d(px, py, x1, y1, x2, y2) and z1 <= pz and pz <= z2
end

-- Where a character is for these tests: a character in a car is where the car
-- is, which is the position the C++ read (m_pMyVehicle->GetPosition()).
local function charPosition(handle)
    local ped = game.ped(handle)
    if ped:isInVehicle() then
        local car = ped:getVehicle()
        if car ~= nil then
            return car:getPosition()
        end
    end
    return ped:getPosition()
end

-- The three questions the LOCATE_* family asks once the box is hit: any means
-- is being there at all, on foot is being there and not in a car, in a car is
-- being there and in one.
local function answer(kind, inCar, inside)
    if not inside then
        return false
    end
    if kind == "any" then
        return true
    end
    if kind == "foot" then
        return not inCar
    end
    return inCar
end

-- Written out here: the questions that are a handle lookup and a comparison.
--
--   219..224  IS_CHAR_IN_CAR, IS_PLAYER_IN_CAR, IS_CHAR_IN_MODEL,
--             IS_PLAYER_IN_MODEL, IS_CHAR_IN_ANY_CAR, IS_PLAYER_IN_ANY_CAR
--   227..262  the twenty-four LOCATE_* that do not ask whether the subject is
--             stopped (the twelve that do are below): the box test, and the
--             on-foot or in-a-car answer
--
-- Still a module call, and why:
--
--   200..213, 215
--             VAR_FLOAT, LVAR_INT/FLOAT, LBRACKET/RBRACKET, REPEAT, ENDREPEAT,
--             IF, IFNOT, ELSE, ENDIF, WHILE, WHILENOT, ENDWHILE,
--             LAUNCH_MISSION: the byte code's own control flow and variables,
--             which utils/scm2lua.py writes as Lua's if/while/repeat, as
--             core/vars.lua's variables and as script.startMission, so no
--             converted script calls them. The C++ switch has no body for them
--             anyway (they hit script_assert), so there is nothing to write.
--   214       ANDOR: how many conditions follow and how they join. The
--             converter writes `and`/`or` into the expression, so nothing
--             calls it; the C++ body is per-thread state that the bridge would
--             keep on its one shared script object.
--   216       MISSION_HAS_FINISHED: ported in core/cmd, where the mission
--             bookkeeping lives.
--   217, 218  STORE_CAR_CHAR_IS_IN, STORE_CAR_PLAYER_IS_IN: engine state a
--             script does not reach from Lua. CTheScripts::StoreVehicleIndex,
--             the interesting-vehicle list, CCarCtrl's random/mission counters
--             and the cleanup entry the opcode adds. Needs peds.storeCarIs /
--             player.storeCarIs written by hand (the bridges of that name are
--             these two opcodes).
--   225, 226  IS_BUTTON_PRESSED, GET_PAD_STATE: GetPadState(player, key). Needs
--             the input module written by hand (input.isButtonPressed).
--   230..259  the twelve LOCATE_STOPPED_*: the stopped test is
--             CTheScripts::IsPedStopped/IsPlayerStopped - the move state, the
--             run-stop and jump animations, bIsStanding, the animation move
--             delta, and for a car its travelled distance. Needs
--             peds.isStopped(handle) / player.isStopped(index).
--   263, 264  CREATE_OBJECT, DELETE_OBJECT: ported in core/cmd.
--             DELETE_OBJECT there does not take the object off the mission
--             cleanup list the way the C++ did; that needs a Lua call for
--             CMissionCleanUp::RemoveEntityFromList (missions.untrackEntity).
--   265..267  ADD_SCORE, IS_SCORE_GREATER, STORE_SCORE: CPlayerInfo's money.
--             Needs stats.money(index) / stats.setMoney(index, amount).
--   268       GIVE_REMOTE_CONTROLLED_CAR_TO_PLAYER: CRemote::GivePlayer-
--             RemoteControlledCar, an engine setup, not a few lines of Lua.
--   269..272  the wanted level: ported in core/cmd (player.setWanted...).
--   273, 274  SET_DEATHARREST_STATE, HAS_DEATHARREST_BEEN_EXECUTED: the
--             deatharrest flag is a CRunningScript field the engine reads when
--             the player dies; a Lua thread has no such field.
--   275..278  ADD_AMMO_TO_PLAYER/CHAR/CAR, IS_PLAYER_STILL_ALIVE: there is no
--             weapon API on the Lua side (CPed::GrantAmmo) and no player health
--             state; 275, 277 and 278 have no body in the C++ switch at all.
--   279       IS_PLAYER_DEAD: CPlayerInfo::m_WBState (wasted).
--   280, 281  IS_CHAR_DEAD, IS_CAR_DEAD: CPed::DyingOrDead() and the vehicle's
--             wrecked status plus bIsDrowning, and both answer true for a
--             handle that no longer resolves - the one place where a gone
--             handle is not an error. Needs peds.isDead / vehicles.isDead
--             written by hand (the bridge of that name is this opcode).
--   282       SET_CHAR_THREAT_SEARCH: m_fearFlags |= the argument. Needs
--             peds.addFearFlags(handle, flags).
--   283       SET_CHAR_THREAT_REACTION: no body in the C++ switch.
--   284, 295  SET_CHAR_OBJ_NO_OBJ, IS_CHAR_OBJECTIVE_PASSED: the objective and
--             bScriptObjectiveCompleted. Needs peds.clearObjective(handle) and
--             an objective-passed question that is not the opcode itself.
--   285..288, 294, 296, 297
--             no body in the C++ switch (commented out or "not implemented"),
--             so the opcode does nothing there and there is nothing to write.
--   289       IS_PLAYER_IN_ZONE: CTheZones' navigation zones (zones.dat). The
--             zone label comes in as a normal string argument. Needs
--             world.playerInZone(index, label).
--   290       IS_PLAYER_PRESSING_HORN: the driver's ped state and the pad's
--             horn. Needs input and a ped-state question.
--   291       HAS_CHAR_SPOTTED_PLAYER: CPed::OurPedCanSeeThisOne, the AI's own
--             visibility test.
--   292       HAS_PAD_IN_HANDS: CPad::GetPad(0)->IsAffectedByController.
--             Needs the input module.
--   298       CREATE_CHAR_INSIDE_CAR: the create's own class choice, the seat,
--             the in-car anims, the vehicle status and the cleanup entry. Needs
--             peds.createInCar(handle, pedType, model); peds.create plus
--             ped:enterVehicle is not the same warp.
--   299       WARP_PLAYER_FROM_CAR_TO_COORD: the player's exit from the car is
--             CPed's own code (RemoveInCarAnims, ReplaceWeaponWhenExiting-
--             Vehicle, the idle animation, ...). Needs player.warpFromCar.

-- The car a ped is in, as the handle the scripts pass around, or nil.
local function carOf(ped)
    if not ped:isInVehicle() then
        return nil
    end
    return game.handle(ped:getVehicle())
end

-- The byte code's box test: the point is inside the box whose half-extents are
-- dX, dY (and dZ), compared the way the C++ compared them.
local function inBox2(px, py, x, y, dx, dy)
    return x - dx <= px and x + dx >= px
        and y - dy <= py and y + dy >= py
end

local function inBox3(px, py, pz, x, y, z, dx, dy, dz)
    return inBox2(px, py, x, y, dx, dy)
        and z - dz <= pz and z + dz >= pz
end

-- Where a character is for these tests: a character in a car is where the car
-- is (the C++ read m_pMyVehicle->GetPosition()).
local function charSpot(handle)
    local ped = game.ped(handle)
    local inCar = ped:isInVehicle()
    local p
    if inCar then
        p = ped:getVehicle():getPosition()
    else
        p = ped:getPosition()
    end
    return p.x, p.y, p.z, inCar
end

-- The player's position, which is CPlayerInfo::GetPos (the car when he is in
-- one), and whether he is in a car.
local function playerSpot(index)
    local px, py, pz = player.coords(index)
    return px, py, pz, game.player():isInVehicle()
end

local function playerPoint2d(index, kind, x, y, dx, dy)
    local px, py, _, inCar = playerSpot(index)
    return answer(kind, inCar, inBox2(px, py, x, y, dx, dy))
end

local function playerPoint3d(index, kind, x, y, z, dx, dy, dz)
    local px, py, pz, inCar = playerSpot(index)
    return answer(kind, inCar, inBox3(px, py, pz, x, y, z, dx, dy, dz))
end

local function charPoint2d(handle, kind, x, y, dx, dy)
    local px, py, _, inCar = charSpot(handle)
    return answer(kind, inCar, inBox2(px, py, x, y, dx, dy))
end

local function charPoint3d(handle, kind, x, y, z, dx, dy, dz)
    local px, py, pz, inCar = charSpot(handle)
    return answer(kind, inCar, inBox3(px, py, pz, x, y, z, dx, dy, dz))
end

-- Around another character: the box is where that character is, and the on foot
-- or in a car answer is still about the subject, not about the target.
local function playerChar2d(index, target, kind, dx, dy)
    local px, py, _, inCar = playerSpot(index)
    local tx, ty = charSpot(target)
    return answer(kind, inCar, inBox2(px, py, tx, ty, dx, dy))
end

local function playerChar3d(index, target, kind, dx, dy, dz)
    local px, py, pz, inCar = playerSpot(index)
    local tx, ty, tz = charSpot(target)
    return answer(kind, inCar, inBox3(px, py, pz, tx, ty, tz, dx, dy, dz))
end

local function charChar2d(handle, target, kind, dx, dy)
    local px, py, _, inCar = charSpot(handle)
    local tx, ty = charSpot(target)
    return answer(kind, inCar, inBox2(px, py, tx, ty, dx, dy))
end

local function charChar3d(handle, target, kind, dx, dy, dz)
    local px, py, pz, inCar = charSpot(handle)
    local tx, ty, tz = charSpot(target)
    return answer(kind, inCar, inBox3(px, py, pz, tx, ty, tz, dx, dy, dz))
end

-- What this file still writes by hand: the commands whose body is a few lines
-- of arithmetic or one shorter call. Every other command in the block is the
-- generated wrapper over the module method the port put there
-- (vehicles.createGenerator, peds.setObjWaitOnFoot, the on-screen timer and
-- counter, the zone tables, the restarts, the sounds, ...).
--
-- The rest of the block does nothing at all in the engine: its body in
-- ProcessCommands300To399 is commented out (the ped and car flags, KILL_CHAR,
-- the favourite car and occupation, the proof flags, the trailered car, the
-- spline camera, the touching tests, ...), so the command falls through to
-- script_assert(0) and a release build runs an unchanged nothing. An empty Lua
-- function would make that permanent, so those keep the generated wrapper.

-- MAP_Z_LOW_LIMIT: a z at or below the map floor is not a height, it says "the
-- ground here". The blip commands below ask the world for it; radar itself
-- keeps the coordinate it is given.
local GROUND_Z = -100.0

local function atGround(x, y, z)
    if z <= GROUND_Z then
        return game.world.groundZ(x, y)
    end
    return z
end

-- What this file still writes by hand: the commands whose body is a few lines
-- of arithmetic over a module method. Every other command in the block is the
-- generated wrapper over the method the port put on its module
-- (peds.setObjWaitOnFoot, vehicles.isStoppedInArea2d, ...).
--
-- The commands whose case in ProcessCommands400To499 is commented out, so the
-- engine already did nothing, keep the generated wrapper because an empty Lua
-- function would make that permanent: SET_CHAR_OBJ_GUARD_AREA,
-- SET_CHAR_OBJ_WAIT_IN_CAR, GIVE_WEAPON_TO_CAR, SET_CURRENT_CAR_WEAPON,
-- SET_CHAR_OBJ_FLEE_CHAR_ON_FOOT_TILL_SAFE, SET_CHAR_OBJ_FOLLOW_CAR_IN_CAR,
-- SET_CHAR_OBJ_FIRE_AT_OBJECT_FROM_VEHICLE, SET_CHAR_OBJ_GOTO_AREA_ON_FOOT,
-- SET_CHAR_OBJ_GOTO_AREA_IN_CAR, SET_CHAR_OBJ_FOLLOW_CAR_ON_FOOT_WITH_OFFSET,
-- SET_CHAR_OBJ_GUARD_ATTACK, PRINT_WITH_NUMBER_SOON, ACTIVATE_CRANE,
-- DEACTIVATE_CRANE, SAVE_VAR_INT and SAVE_VAR_FLOAT.
--
-- IS_CAR_STUCK_ON_ROOF, ADD_UPSIDEDOWN_CAR_CHECK and
-- REMOVE_UPSIDEDOWN_CAR_CHECK have no case in the C++ switch at all, and
-- core/cmd already writes the three from core/vehiclechecks.lua.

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

-- The measurements switch, and the two conversions behind it. The answers
-- follow src/core/config.h, which defines USE_MEASUREMENTS_IN_METERS and
-- USE_PRECISE_MEASUREMENT_CONVERTION for this build: metres, and the precise
-- constants of src/control/Script.h (METERS_IN_FOOT 0.3048f, FEET_IN_METER
-- 3.28084f, not the older 0.3 and 3.33).
local METRES_IN_FOOT = 0.3048

local FEET_IN_METRE = 3.28084

-- The box around the object, as a centre and three half widths. A half width
-- is used as it comes, so a negative one answers "no" everywhere: the body
-- subtracts and adds it without putting the pair in order.
local function inBox2D(p, o, dx, dy)
    return o.x - dx <= p.x and o.x + dx >= p.x
        and o.y - dy <= p.y and o.y + dy >= p.y
end

local function inBox3D(p, o, dx, dy, dz)
    return inBox2D(p, o, dx, dy) and o.z - dz <= p.z and o.z + dz >= p.z
end

-- The last argument of the six below is the byte code's debug flag. In the
-- body it does two things: it asks the script debugger to highlight the area,
-- and with CTheScripts::DbgFlag on it draws the box. The highlight is
-- script.highlightArea, the same CTheScripts::HighlightImportantArea call; its
-- id is what tells two areas apart, and the byte code passed the script's own
-- address for it, so the command number is used here and no two areas share
-- one.
-- The DbgFlag box is engine drawing with no Lua entry point (game.setDebugDraw
-- sets the flag and nothing draws with it), so that half is not carried over.
local function highlightArea(id, debug, o, dx, dy, z)
    if debug ~= 0 then
        script.highlightArea(id, o.x - dx, o.y - dy, o.x + dx, o.y + dy, z)
    end
end

-- the bodies ask for these by name
common.blipZ = blipZ
common.degrees = degrees
common.within2d = within2d
common.within3d = within3d
common.charPosition = charPosition
common.answer = answer
common.carOf = carOf
common.inBox2 = inBox2
common.inBox3 = inBox3
common.charSpot = charSpot
common.playerSpot = playerSpot
common.playerPoint2d = playerPoint2d
common.playerPoint3d = playerPoint3d
common.charPoint2d = charPoint2d
common.charPoint3d = charPoint3d
common.playerChar2d = playerChar2d
common.playerChar3d = playerChar3d
common.charChar2d = charChar2d
common.charChar3d = charChar3d
common.GROUND_Z = GROUND_Z
common.atGround = atGround
common.swapPair = swapPair
common.inArea2D = inArea2D
common.inArea3D = inArea3D
common.pedPosition = pedPosition
common.METRES_IN_FOOT = METRES_IN_FOOT
common.FEET_IN_METRE = FEET_IN_METRE
common.inBox2D = inBox2D
common.inBox3D = inBox3D
common.highlightArea = highlightArea

return common
