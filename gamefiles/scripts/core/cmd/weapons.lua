-- Cmd: the weapons commands, written by hand.
--
-- A function here takes the name over from the opcode table in
-- core/cmd/builtin.lua and is loaded after it.

local modelArg = require("core.cmd.model")

-- the ammo is the quantity, so the two forms only differ in which slot it is in
-- (and the model is the script's number, translated here)
function cmd.CREATE_PICKUP_WITH_AMMO(model, type, ammo, x, y, z)
    return pickups.create(modelArg.arg("CREATE_PICKUP_WITH_AMMO", model), type,
        x, y, z, ammo)
end
