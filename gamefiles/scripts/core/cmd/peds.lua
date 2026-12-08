-- Cmd: the peds commands, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/peds.lua) and is loaded after it.

local common = require("core.cmd.common")
local degrees, within2d, within3d, charPosition, carOf = common.degrees, common.within2d, common.within3d, common.charPosition, common.carOf
local charPoint2d, charPoint3d, charChar2d, charChar3d, inArea2D = common.charPoint2d, common.charPoint3d, common.charChar2d, common.charChar3d, common.inArea2D
local inArea3D, pedPosition = common.inArea3D, common.pedPosition

-- Characters and vehicles: the handle the opcodes use is a pool slot, and the
-- object API already turns one into an object, so these are a lookup and a
-- method call. An invalid handle returns nothing instead of crashing.
function cmd.GET_CHAR_COORDINATES(handle)
    local ped = game.ped(handle)
    if ped == nil then return 0.0, 0.0, 0.0 end
    local p = ped:getPosition()
    return p.x, p.y, p.z
end

function cmd.SET_CHAR_COORDINATES(handle, x, y, z)
    local ped = game.ped(handle)
    if ped ~= nil then ped:setPosition(x, y, z) end
end

function cmd.GET_CHAR_HEADING(handle)
    local ped = game.ped(handle)
    if ped == nil then return 0.0 end
    if ped:isInVehicle() then
        local car = ped:getVehicle()
        if car ~= nil then return degrees(car:getHeading()) end
    end
    return degrees(ped:getHeading())
end

function cmd.SET_CHAR_HEADING(handle, heading)
    local ped = game.ped(handle)
    -- a ped in a car does not turn, the car does; and the opcode sets the
    -- rotation the ped is turning to, not only where it faces this frame
    if ped ~= nil and not ped:isInVehicle() then
        ped:setRotation(math.rad(heading))
    end
end

function cmd.GET_CHAR_HEALTH(handle)
    local ped = game.ped(handle)
    if ped == nil then return 0 end
    return math.floor(ped:getHealth())
end

function cmd.SET_CHAR_HEALTH(handle, health)
    local ped = game.ped(handle)
    if ped == nil then
        return
    end
    -- zero is not "no health left", it is the opcode's way of killing a
    -- character: in a car the ped is set dead and flagged for destruction, on
    -- foot it is set to die
    if health ~= 0 then
        ped:setHealth(health)
    elseif ped:isInVehicle() then
        ped:setDead()
    else
        ped:setDie()
    end
end

function cmd.GET_CHAR_ARMOUR(handle)
    local ped = game.ped(handle)
    if ped == nil then return 0 end
    return math.floor(ped:getArmour())
end

function cmd.SET_CHAR_ARMOUR(handle, armour)
    local ped = game.ped(handle)
    if ped ~= nil then ped:setArmour(armour) end
end

function cmd.DELETE_CHAR(handle)
    script.removePed(handle)
    missions.untrack(handle, "ped")
end

-- CREATE_CHAR stays on the generated table for now. peds.create is written
-- (src/script/LuaPeds.cpp) but every test crashed: the script model id goes
-- through CModelRegistry::ForScript, which expects the id the .scm used, and
-- with mods moving models a value that is already a slot does not survive it.
-- It needs a converted mission (which passes script ids) to verify.
--
-- What it does need here is its model in memory: the ped is built with the
-- model (its clump and animation frames), so an unloaded one built a ped with
-- nothing to animate. The cop types pick their model from the one the script
-- named, so the request is right for them too.
function cmd.CREATE_CHAR(pedType, model, x, y, z)
    streaming.request(model)
    streaming.loadAll()
    return peds.createChar(pedType, model, x, y, z)
end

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

-- 219 IS_CHAR_IN_CAR: in that car, not merely in a car.
function cmd.IS_CHAR_IN_CAR(handle, vehicle)
    local car = carOf(game.ped(handle))
    return car ~= nil and car == vehicle
end

-- 221 IS_CHAR_IN_MODEL: the model of the car the character is sitting in. The
-- model is compared as the script gives it, which is what the opcode did.
function cmd.IS_CHAR_IN_MODEL(handle, model)
    local ped = game.ped(handle)
    if not ped:isInVehicle() then
        return false
    end
    return ped:getVehicle():model() == model
end

-- 223 IS_CHAR_IN_ANY_CAR
function cmd.IS_CHAR_IN_ANY_CAR(handle)
    return game.ped(handle):isInVehicle()
end

-- 236 LOCATE_CHAR_ANY_MEANS_2D
function cmd.LOCATE_CHAR_ANY_MEANS_2D(handle, x, y, dx, dy, debug)
    if debug ~= 0 then return peds.locateAnyMeans2d(handle, x, y, dx, dy, debug) end
    return charPoint2d(handle, "any", x, y, dx, dy)
end

-- 237 LOCATE_CHAR_ON_FOOT_2D
function cmd.LOCATE_CHAR_ON_FOOT_2D(handle, x, y, dx, dy, debug)
    if debug ~= 0 then return peds.locateOnFoot2d(handle, x, y, dx, dy, debug) end
    return charPoint2d(handle, "foot", x, y, dx, dy)
end

-- 238 LOCATE_CHAR_IN_CAR_2D
function cmd.LOCATE_CHAR_IN_CAR_2D(handle, x, y, dx, dy, debug)
    if debug ~= 0 then return peds.locateInCar2d(handle, x, y, dx, dy, debug) end
    return charPoint2d(handle, "car", x, y, dx, dy)
end

-- 242 LOCATE_CHAR_ANY_MEANS_CHAR_2D
function cmd.LOCATE_CHAR_ANY_MEANS_CHAR_2D(handle, target, dx, dy, debug)
    if debug ~= 0 then return peds.locateCharAnyMeansChar2d(handle, target, dx, dy, debug) end
    return charChar2d(handle, target, "any", dx, dy)
end

-- 243 LOCATE_CHAR_ON_FOOT_CHAR_2D
function cmd.LOCATE_CHAR_ON_FOOT_CHAR_2D(handle, target, dx, dy, debug)
    if debug ~= 0 then return peds.locateCharOnFootChar2d(handle, target, dx, dy, debug) end
    return charChar2d(handle, target, "foot", dx, dy)
end

-- 244 LOCATE_CHAR_IN_CAR_CHAR_2D
function cmd.LOCATE_CHAR_IN_CAR_CHAR_2D(handle, target, dx, dy, debug)
    if debug ~= 0 then return peds.locateCharInCarChar2d(handle, target, dx, dy, debug) end
    return charChar2d(handle, target, "car", dx, dy)
end

-- 254 LOCATE_CHAR_ANY_MEANS_3D
function cmd.LOCATE_CHAR_ANY_MEANS_3D(handle, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateAnyMeans3d(handle, x, y, z, dx, dy, dz, debug) end
    return charPoint3d(handle, "any", x, y, z, dx, dy, dz)
end

-- 255 LOCATE_CHAR_ON_FOOT_3D
function cmd.LOCATE_CHAR_ON_FOOT_3D(handle, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateOnFoot3d(handle, x, y, z, dx, dy, dz, debug) end
    return charPoint3d(handle, "foot", x, y, z, dx, dy, dz)
end

-- 256 LOCATE_CHAR_IN_CAR_3D
function cmd.LOCATE_CHAR_IN_CAR_3D(handle, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateInCar3d(handle, x, y, z, dx, dy, dz, debug) end
    return charPoint3d(handle, "car", x, y, z, dx, dy, dz)
end

-- 260 LOCATE_CHAR_ANY_MEANS_CHAR_3D
function cmd.LOCATE_CHAR_ANY_MEANS_CHAR_3D(handle, target, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateCharAnyMeansChar3d(handle, target, dx, dy, dz, debug) end
    return charChar3d(handle, target, "any", dx, dy, dz)
end

-- 261 LOCATE_CHAR_ON_FOOT_CHAR_3D
function cmd.LOCATE_CHAR_ON_FOOT_CHAR_3D(handle, target, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateCharOnFootChar3d(handle, target, dx, dy, dz, debug) end
    return charChar3d(handle, target, "foot", dx, dy, dz)
end

-- 262 LOCATE_CHAR_IN_CAR_CHAR_3D
function cmd.LOCATE_CHAR_IN_CAR_CHAR_3D(handle, target, dx, dy, dz, debug)
    if debug ~= 0 then return peds.locateCharInCarChar3d(handle, target, dx, dy, dz, debug) end
    return charChar3d(handle, target, "car", dx, dy, dz)
end

-- 389 IS_CHAR_HEALTH_GREATER: the health the character has, not the maximum it
-- was given.
function cmd.IS_CHAR_HEALTH_GREATER(handle, health)
    local ped = game.ped(handle)
    if ped == nil then return false end
    return ped:getHealth() > health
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

function cmd.IS_CHAR_IN_AREA_IN_CAR_2D(handle, infX, infY, supX, supY)
    local ped = game.ped(handle)
    if not inArea2D(pedPosition(ped), infX, infY, supX, supY) then
        return false
    end
    return ped:isInVehicle()
end

function cmd.IS_CHAR_IN_AREA_ON_FOOT_3D(handle, infX, infY, infZ, supX, supY, supZ)
    local ped = game.ped(handle)
    if not inArea3D(pedPosition(ped), infX, infY, infZ, supX, supY, supZ) then
        return false
    end
    return not ped:isInVehicle()
end

function cmd.IS_CHAR_IN_AREA_IN_CAR_3D(handle, infX, infY, infZ, supX, supY, supZ)
    local ped = game.ped(handle)
    if not inArea3D(pedPosition(ped), infX, infY, infZ, supX, supY, supZ) then
        return false
    end
    return ped:isInVehicle()
end

-- Written out here: the four commands of the block whose whole body is a call
-- the Lua API already has, or two numbers and a clamp.
--
--   864 ADD_ARMOUR_TO_CHAR        ped:getArmour/setArmour around the 0..100
--                                 clamp
--   875 WARP_CHAR_INTO_CAR        ped:enterVehicle, which is the same pair of
--                                 calls (SetObjective ENTER_CAR_AS_DRIVER,
--                                 then WarpPedIntoCar)
--   878 PRINT_WITH_2_NUMBERS_BIG  messages.printBigWithNumber, with the style
--                                 handed over one lower
--   884 SET_CAMERA_BEHIND_PLAYER  playback.behindPlayer
--
-- What is still a module call, and why.
--
-- A flag on an entity that no Lua binding writes. The C++ body is one line and
-- the module method is that same body, so there is nothing to move until the
-- setter exists: 817 SET_PLAYER_NEVER_GETS_TIRED (m_bInfiniteSprint),
-- 818 SET_PLAYER_FAST_RELOAD (m_bFastReload), 823 SET_PLAYER_VISIBLE and
-- 824 SET_CHAR_VISIBLE (bIsVisible), 819 SET_CHAR_BLEEDING (bPedIsBleeding),
-- 849 SET_CHAR_STAY_IN_SAME_PLACE (bKindaStayInSamePlace, which PedAI reads),
-- 888 SET_CHAR_OBJ_STEAL_ANY_CAR and 870 SET_CHAR_OBJ_HAIL_TAXI (the objective
-- and bScriptObjectiveCompleted), 804 ANCHOR_BOAT (m_bIsAnchored). The two
-- object ones are the same story with no object handle in Lua at all, which is
-- why the block's most used command is still a module call:
-- 899 SET_OBJECT_COLLISION (bUsesCollision) and 898 SET_OBJECT_VELOCITY
-- (SetMoveSpeed with METERS_PER_SECOND_TO_GAME_SPEED).
--
-- The command needs a player by index, and the only ped Lua reaches is
-- game.player(), the player in focus, not player N: 863 ADD_ARMOUR_TO_PLAYER
-- (also needs CPlayerInfo::m_nMaxArmour for the clamp) and
-- 874 WARP_PLAYER_INTO_CAR. The ped:enterVehicle half of 874 is already there,
-- so it is one player.ped(index) away.
--
-- 883 SET_CHAR_WAIT_STATE: the wait state is CPed's own, not script state. The
-- command calls CPed::SetWaitState, which spends its whole switch on the
-- engine: IsPedInControl, a CAnimManager::BlendAnimation per state with the
-- finish and delete callbacks that lead back into CPed::FinishedWaitCB, the
-- move state and move anim, m_headingRate, m_nWaitTimer, and the special case
-- that a random ped jacking a car drops its objective. CPed::Wait then reads
-- m_nWaitState every tick and plays the matching fade-out through
-- ClearWaitState. A table of tick number and timer in Lua would be invisible to
-- all of that, so the state has to stay on the ped and the module method stays.
--
-- The rest of the block is engine work with no Lua entry point:
-- 800/801 IS_CHAR_IN_CHARS_GROUP and IS_CHAR_IN_PLAYERS_GROUP (m_leader and
-- bWaitForLeaderToComeCloser), 802/803 EXPLODE_*_HEAD (InflictDamage, a sniper
-- round to the head), 805 SET_ZONE_GROUP (the zone table), 806/807
-- START_*_FIRE (a script fire, and the handle it returns), 808
-- GET_RANDOM_CAR_OF_TYPE_IN_AREA (the vehicle pool sweep and the cleanup entry),
-- 810 HAS_RESPRAY_HAPPENED, 822 SET_FREE_RESPRAYS, 865/866 OPEN_GARAGE and
-- CLOSE_GARAGE (CGarages), 811 SET_CAMERA_ZOOM (the two camera modes' zoom
-- fields), 813 SET_CAR_RAM_CAR (CCarAI), 820 SET_CAR_FUNNY_SUSPENSION (the body
-- says "no action"; the only thing left of it is the handle check, which the
-- module call already does), 826 IS_AREA_OCCUPIED (a world cube search),
-- 846 ROTATE_OBJECT and 847 SLIDE_OBJECT (heading arithmetic plus the angled
-- collision-box sweep), 848 REMOVE_CHAR_ELEGANTLY (CharCreatedBy, bFadeOut,
-- ClearLeader, the population count), 851 UNDRESS_CHAR and 852 DRESS_CHAR,
-- 861 PLACE_OBJECT_RELATIVE_TO_CAR, 862 MAKE_OBJECT_TARGETTABLE,
-- 867 WARP_CHAR_FROM_CAR_TO_COORD (the whole exit-from-car sequence),
-- 868 SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE (the world search and the
-- invisibility swap list), 871 HAS_OBJECT_BEEN_DAMAGED (bRenderDamaged or not
-- visible), 887 CREATE_RANDOM_CHAR (the zone's ped group and the model load).
--
-- The command's case in the C++ switch is commented out, so it falls through to
-- script_assert(0) and a release build runs an unchanged nothing. An empty Lua
-- function would make that nothing permanent, so those keep the generated
-- wrapper: 809, 814, 815, 816, 821, 825, 827, 828, 829, 830, 843, 844, 845, 850,
-- 853, 854, 855, 856, 857, 858, 859, 860, 869, 872, 873, 876, 877, 879, 880,
-- 881, 882, 885, 886, 889..894, 895, 896, 897.
--
-- The command is already written in core/cmd, so it is not repeated here:
-- 812 CREATE_PICKUP_WITH_AMMO and the whole text group, 831 DISPLAY_TEXT and
-- 832..842 SET_TEXT_*.

-- 864 ADD_ARMOUR_TO_CHAR: what the character has plus the amount, held between
-- 0 and 100. The three-branch form is the C++ Clamp, which passes a value that
-- is neither too low nor too high (a NaN included) through unchanged;
-- math.min/math.max would answer differently for that one value.
function cmd.ADD_ARMOUR_TO_CHAR(handle, amount)
    local ped = game.ped(handle)
    local armour = ped:getArmour() + amount
    if armour < 0.0 then
        armour = 0.0
    elseif armour > 100.0 then
        armour = 100.0
    end
    ped:setArmour(armour)
end

-- 875 WARP_CHAR_INTO_CAR: the objective then the warp, which is ped:enterVehicle
-- exactly - SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, car) followed by
-- WarpPedIntoCar(car).
function cmd.WARP_CHAR_INTO_CAR(handle, vehicle)
    game.ped(handle):enterVehicle(game.vehicle(vehicle))
end
