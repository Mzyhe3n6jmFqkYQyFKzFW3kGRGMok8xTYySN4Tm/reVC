-- Cmd: the weapons commands, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/weapons.lua) and is loaded after it.

-- the ammo is the quantity, so the two forms only differ in which slot it is in
function cmd.CREATE_PICKUP_WITH_AMMO(model, type, ammo, x, y, z)
    return pickups.create(model, type, x, y, z, ammo)
end
