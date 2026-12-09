-- Cmd: the objects commands, written by hand.
--
-- A function here takes the name over from the opcode table in
-- core/cmd/builtin.lua and is loaded after it.

local common = require("core.cmd.common")
local modelArg = require("core.cmd.model")
local GROUND_Z, pedPosition, inBox2D, inBox3D, highlightArea = common.GROUND_Z, common.pedPosition, common.inBox2D, common.inBox3D, common.highlightArea

-- objects: created in the world and identified by a pool handle, exactly like
-- the byte code did. The model is a name: modelArg turns the number the
-- converted script passes into one, the negative LOAD_SPECIAL_MODEL slots
-- included.
function cmd.CREATE_OBJECT(model, x, y, z)
    return objects.create(modelArg.arg("CREATE_OBJECT", model), x, y, z)
end

function cmd.DELETE_OBJECT(handle)
    objects.remove(handle)
    -- the engine took a deleted entity off the mission list as well; a stale
    -- entry would later hand a reused pool slot back to the mission
    missions.untrack(handle, "object")
end

-- 1138 LOCATE_CHAR_ANY_MEANS_OBJECT_2D: whether the character is inside the
-- box around the object, in a car or on foot. The highlight is drawn whether
-- the answer is yes or no, as the body does it after the flag is set.
function cmd.LOCATE_CHAR_ANY_MEANS_OBJECT_2D(handle, object, dx, dy, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox2D(pedPosition(ped), o, dx, dy)
    highlightArea(1138, debug, o, dx, dy, GROUND_Z)
    return inside
end

-- 1139 LOCATE_CHAR_ON_FOOT_OBJECT_2D: the same box, and on top of it that the
-- character is not in a car.
function cmd.LOCATE_CHAR_ON_FOOT_OBJECT_2D(handle, object, dx, dy, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox2D(pedPosition(ped), o, dx, dy)
    highlightArea(1139, debug, o, dx, dy, GROUND_Z)
    if not inside then
        return false
    end
    return not ped:isInVehicle()
end

-- 1140 LOCATE_CHAR_IN_CAR_OBJECT_2D: and that he is in one.
function cmd.LOCATE_CHAR_IN_CAR_OBJECT_2D(handle, object, dx, dy, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox2D(pedPosition(ped), o, dx, dy)
    highlightArea(1140, debug, o, dx, dy, GROUND_Z)
    if not inside then
        return false
    end
    return ped:isInVehicle()
end

-- 1141..1143 the three 3D forms: the same box with a half height, and the
-- highlight stands on the object's own z instead of the map floor.
function cmd.LOCATE_CHAR_ANY_MEANS_OBJECT_3D(handle, object, dx, dy, dz, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox3D(pedPosition(ped), o, dx, dy, dz)
    highlightArea(1141, debug, o, dx, dy, o.z)
    return inside
end

function cmd.LOCATE_CHAR_ON_FOOT_OBJECT_3D(handle, object, dx, dy, dz, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox3D(pedPosition(ped), o, dx, dy, dz)
    highlightArea(1142, debug, o, dx, dy, o.z)
    if not inside then
        return false
    end
    return not ped:isInVehicle()
end

function cmd.LOCATE_CHAR_IN_CAR_OBJECT_3D(handle, object, dx, dy, dz, debug)
    local ped = game.ped(handle)
    local o = game.object(object):getPosition()
    local inside = inBox3D(pedPosition(ped), o, dx, dy, dz)
    highlightArea(1143, debug, o, dx, dy, o.z)
    if not inside then
        return false
    end
    return ped:isInVehicle()
end

-- 1453 DUMMY: the mobile block's "unknown, and it takes no parameters", which
-- is a bare return.
function cmd.DUMMY()
end
