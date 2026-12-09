-- Cmd: the pickups commands, written by hand.
--
-- A function here takes the name over from the opcode table in
-- core/cmd/builtin.lua and is loaded after it.

local modelArg = require("core.cmd.model")

-- The model is the script's number in, and a name out: modelArg is the
-- translation, and pickups.create only ever sees the name.
function cmd.CREATE_PICKUP(model, type, x, y, z)
    return pickups.create(modelArg.arg("CREATE_PICKUP", model), type, x, y, z, 0)
end

function cmd.REMOVE_PICKUP(handle)
    pickups.remove(handle)
end

function cmd.HAS_PICKUP_BEEN_COLLECTED(handle)
    return pickups.isCollected(handle)
end

function cmd.IS_ANY_PICKUP_AT_COORDS(x, y, z)
    return pickups.anyAt(x, y, z)
end
