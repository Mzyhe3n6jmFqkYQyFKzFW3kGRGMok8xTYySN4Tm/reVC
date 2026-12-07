-- Cmd: opcodes 100..199, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0100_0199.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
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
--             variable access as scm.int/setInt and Lua locals, so a converted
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
--             DELETE_CAR, GET/SET_CAR_COORDINATES: written in core/cmd.lua.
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
--             GET_MINUTES_TO_TIME_OF_DAY: written in core/cmd.lua.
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

-- 152 GENERATE_RANDOM_FLOAT: three draws thrown away and a fourth scaled to
-- 0..1, which is exactly the engine's own float draw (game.randomFloat), so the
-- command reads from the same stream the byte code did. The C++ case is gone
-- with the byte code pointer; this is its FIX_BUGS body.
function cmd.GENERATE_RANDOM_FLOAT()
    return game.randomFloat()
end
cmd.ported.GENERATE_RANDOM_FLOAT = true

-- 163 IS_CHAR_IN_AREA_2D: the box, and the character's own body or the car it
-- is sitting in. The last argument asks the engine to outline the box for the
-- script debugger (CTheScripts::HighlightImportantArea), which has no Lua call,
-- so that one case stays the module method - the body the generated wrapper
-- called. A missing flag reads as 0, in which case nothing is drawn.
function cmd.IS_CHAR_IN_AREA_2D(handle, x1, y1, x2, y2, debug)
    if debug and debug ~= 0 then
        return peds.isInArea2d(handle, x1, y1, x2, y2, debug)
    end
    local p = charPosition(handle)
    return within2d(p.x, p.y, x1, y1, x2, y2)
end
cmd.ported.IS_CHAR_IN_AREA_2D = true

-- 164 IS_CHAR_IN_AREA_3D: the same, with z. The six numbers are x1, y1, z1,
-- x2, y2, z2 in that order - the order the C++ read them in, which is how the
-- byte code laid them out.
function cmd.IS_CHAR_IN_AREA_3D(handle, x1, y1, z1, x2, y2, z2, debug)
    if debug and debug ~= 0 then
        return peds.isInArea3d(handle, x1, y1, z1, x2, y2, z2, debug)
    end
    local p = charPosition(handle)
    return within3d(p.x, p.y, p.z, x1, y1, z1, x2, y2, z2)
end
cmd.ported.IS_CHAR_IN_AREA_3D = true

-- 176 IS_CAR_IN_AREA_2D: the box around the car's own position.
function cmd.IS_CAR_IN_AREA_2D(handle, x1, y1, x2, y2, debug)
    if debug and debug ~= 0 then
        return vehicles.isInArea2d(handle, x1, y1, x2, y2, debug)
    end
    local p = game.vehicle(handle):getPosition()
    return within2d(p.x, p.y, x1, y1, x2, y2)
end
cmd.ported.IS_CAR_IN_AREA_2D = true

-- 177 IS_CAR_IN_AREA_3D
function cmd.IS_CAR_IN_AREA_3D(handle, x1, y1, z1, x2, y2, z2, debug)
    if debug and debug ~= 0 then
        return vehicles.isInArea3d(handle, x1, y1, z1, x2, y2, z2, debug)
    end
    local p = game.vehicle(handle):getPosition()
    return within3d(p.x, p.y, p.z, x1, y1, z1, x2, y2, z2)
end
cmd.ported.IS_CAR_IN_AREA_3D = true

-- 197 RETURN_TRUE, 198 RETURN_FALSE: the C++ cases are commented out (each was
-- one UpdateCompareFlag call), and the flag is the answer the command gives. A
-- converted script never calls them - the converter writes a bare `true` for a
-- command that is not a condition - but a hand-written one that does now gets
-- the answer instead of a nil, which is also false.
function cmd.RETURN_TRUE()
    return true
end
cmd.ported.RETURN_TRUE = true

function cmd.RETURN_FALSE()
    return false
end
cmd.ported.RETURN_FALSE = true

return true
