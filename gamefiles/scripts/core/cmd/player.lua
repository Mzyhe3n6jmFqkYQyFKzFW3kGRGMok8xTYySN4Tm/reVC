-- Cmd: the player commands, written by hand.
--
-- A function here takes the name over from the opcode table in
-- core/cmd/builtin.lua and is loaded after it.

local common = require("core.cmd.common")
local modelArg = require("core.cmd.model")
local carOf, playerPoint2d, playerPoint3d, playerChar2d, playerChar3d = common.carOf, common.playerPoint2d, common.playerPoint3d, common.playerChar2d, common.playerChar3d

function cmd.MAKE_PLAYER_FIRE_PROOF(index, on)
    player.fireProof(index, on ~= 0)
end

function cmd.INCREASE_PLAYER_MAX_HEALTH(index, amount)
    player.maxHealth(index, amount)
end

function cmd.INCREASE_PLAYER_MAX_ARMOUR(index, amount)
    player.maxArmour(index, amount)
end

function cmd.GET_PLAYER_COORDINATES(index)
    return player.coords(index)
end

-- 220 IS_PLAYER_IN_CAR: the same question about the player. The index names a
-- player slot and there is one (NUMPLAYERS), the one game.player() answers.
function cmd.IS_PLAYER_IN_CAR(index, vehicle)
    local car = carOf(game.player())
    return car ~= nil and car == vehicle
end

-- 222 IS_PLAYER_IN_MODEL: the model of the car he is in, and the script's
-- model number resolved to the slot it lives in now.
function cmd.IS_PLAYER_IN_MODEL(index, model)
    local ped = game.player()
    if not ped:isInVehicle() then
        return false
    end
    return ped:getVehicle():model() == modelArg.slot(model)
end

-- 224 IS_PLAYER_IN_ANY_CAR
function cmd.IS_PLAYER_IN_ANY_CAR(index)
    return game.player():isInVehicle()
end

-- The debug flag is the one thing here that is not the question itself: a
-- nonzero value asks the engine to outline the box for the script debugger
-- (CTheScripts::HighlightImportantArea), and that drawing has no Lua call. That
-- one case is the module method, which is the body the generated wrapper
-- called; everything else is the lines above.

-- 227 LOCATE_PLAYER_ANY_MEANS_2D
function cmd.LOCATE_PLAYER_ANY_MEANS_2D(index, x, y, dx, dy, debug)
    if debug ~= 0 then return player.locateAnyMeans2d(index, x, y, dx, dy, debug) end
    return playerPoint2d(index, "any", x, y, dx, dy)
end

-- 228 LOCATE_PLAYER_ON_FOOT_2D
function cmd.LOCATE_PLAYER_ON_FOOT_2D(index, x, y, dx, dy, debug)
    if debug ~= 0 then return player.locateOnFoot2d(index, x, y, dx, dy, debug) end
    return playerPoint2d(index, "foot", x, y, dx, dy)
end

-- 229 LOCATE_PLAYER_IN_CAR_2D
function cmd.LOCATE_PLAYER_IN_CAR_2D(index, x, y, dx, dy, debug)
    if debug ~= 0 then return player.locateInCar2d(index, x, y, dx, dy, debug) end
    return playerPoint2d(index, "car", x, y, dx, dy)
end

-- 233 LOCATE_PLAYER_ANY_MEANS_CHAR_2D
function cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_2D(index, target, dx, dy, debug)
    if debug ~= 0 then return player.locateAnyMeansChar2d(index, target, dx, dy, debug) end
    return playerChar2d(index, target, "any", dx, dy)
end

-- 234 LOCATE_PLAYER_ON_FOOT_CHAR_2D
function cmd.LOCATE_PLAYER_ON_FOOT_CHAR_2D(index, target, dx, dy, debug)
    if debug ~= 0 then return player.locateOnFootChar2d(index, target, dx, dy, debug) end
    return playerChar2d(index, target, "foot", dx, dy)
end

-- 235 LOCATE_PLAYER_IN_CAR_CHAR_2D
function cmd.LOCATE_PLAYER_IN_CAR_CHAR_2D(index, target, dx, dy, debug)
    if debug ~= 0 then return player.locateInCarChar2d(index, target, dx, dy, debug) end
    return playerChar2d(index, target, "car", dx, dy)
end

-- 245 LOCATE_PLAYER_ANY_MEANS_3D
function cmd.LOCATE_PLAYER_ANY_MEANS_3D(index, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateAnyMeans3d(index, x, y, z, dx, dy, dz, debug) end
    return playerPoint3d(index, "any", x, y, z, dx, dy, dz)
end

-- 246 LOCATE_PLAYER_ON_FOOT_3D
function cmd.LOCATE_PLAYER_ON_FOOT_3D(index, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateOnFoot3d(index, x, y, z, dx, dy, dz, debug) end
    return playerPoint3d(index, "foot", x, y, z, dx, dy, dz)
end

-- 247 LOCATE_PLAYER_IN_CAR_3D
function cmd.LOCATE_PLAYER_IN_CAR_3D(index, x, y, z, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateInCar3d(index, x, y, z, dx, dy, dz, debug) end
    return playerPoint3d(index, "car", x, y, z, dx, dy, dz)
end

-- 251 LOCATE_PLAYER_ANY_MEANS_CHAR_3D
function cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_3D(index, target, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateAnyMeansChar3d(index, target, dx, dy, dz, debug) end
    return playerChar3d(index, target, "any", dx, dy, dz)
end

-- 252 LOCATE_PLAYER_ON_FOOT_CHAR_3D
function cmd.LOCATE_PLAYER_ON_FOOT_CHAR_3D(index, target, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateOnFootChar3d(index, target, dx, dy, dz, debug) end
    return playerChar3d(index, target, "foot", dx, dy, dz)
end

-- 253 LOCATE_PLAYER_IN_CAR_CHAR_3D
function cmd.LOCATE_PLAYER_IN_CAR_CHAR_3D(index, target, dx, dy, dz, debug)
    if debug ~= 0 then return player.locateInCarChar3d(index, target, dx, dy, dz, debug) end
    return playerChar3d(index, target, "car", dx, dy, dz)
end

-- 884 SET_CAMERA_BEHIND_PLAYER: the camera behind the player it is following,
-- which is playback's own call.
function cmd.SET_CAMERA_BEHIND_PLAYER()
    playback.behindPlayer()
end
