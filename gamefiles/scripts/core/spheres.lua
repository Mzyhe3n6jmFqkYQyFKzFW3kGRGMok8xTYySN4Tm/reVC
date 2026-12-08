-- The spheres a script draws: ADD_SPHERE, which is a trigger volume the
-- mission watches, and DRAW_SPHERE, which is a marker for one tick. The list is
-- here because it is script state; the engine only draws it, once a rendered
-- frame, through spheres.draw, and script.drawSphere is the one marker call.
--
-- Markers live for exactly one drawn frame, so placing them during the update
-- tick would make them blink at the frame rates the game runs at now: 30
-- placements a second against 240 draws is a marker that is missing in seven
-- frames out of eight. So the tick only says "a new tick" (spheres.tick, which
-- forgets the DRAW_SPHERE markers) and the drawing happens in the frame that
-- draws them, after which the engine's markers reset as usual.
--
-- A handle is the byte code's: a slot in the low 16 bits and a generation in
-- the high ones, kept below 0x80000000 so it survives a trip through a script
-- variable (the converted scripts store it in one). A handle from a sphere that
-- was removed does not name the next one in the same slot, because its
-- generation is older.

---@class spheres
spheres = spheres or {}

local MAX_SPHERES = 16

-- one per slot: a sphere, or nil when the slot is free
local used = {}
-- the last generation each slot handed out
local generation = {}
-- the DRAW_SPHERE markers of this tick
local oneTick = {}

---@param handle integer|nil
---@return integer|nil slot
local function slotOf(handle)
    if handle == nil or handle < 0 then
        return nil
    end
    local slot = handle & 0xFFFF
    local gen = (handle >> 16) & 0x7FFF
    if slot >= MAX_SPHERES or generation[slot] ~= gen or used[slot] == nil then
        return nil
    end
    return slot
end

--- Adds a sphere and returns the handle the byte code would have stored, or -1
--- when all sixteen slots are taken.
---@param x number
---@param y number
---@param z number below the map floor means the ground
---@param radius number
---@return integer
function spheres.add(x, y, z, radius)
    if z <= -100.0 then
        z = game.world.groundZ(x, y)
    end
    for slot = 0, MAX_SPHERES - 1 do
        if used[slot] == nil then
            local gen = (generation[slot] or 0) + 1
            if gen > 0x7FFF then
                gen = 1
            end
            generation[slot] = gen
            used[slot] = { x = x, y = y, z = z, radius = radius }
            return slot | (gen << 16)
        end
    end
    return -1
end

---@param handle integer
function spheres.remove(handle)
    local slot = slotOf(handle)
    if slot ~= nil then
        used[slot] = nil
    end
end

--- A marker for this tick only (DRAW_SPHERE).
---@param x number
---@param y number
---@param z number
---@param radius number
function spheres.drawAt(x, y, z, radius)
    oneTick[#oneTick + 1] = { x = x, y = y, z = z, radius = radius }
end

--- A new tick: the one-tick markers are gone.
function spheres.tick()
    oneTick = {}
end

--- Draws every sphere; called once a rendered frame from C++.
function spheres.draw()
    for slot = 0, MAX_SPHERES - 1 do
        local sphere = used[slot]
        if sphere ~= nil then
            script.drawSphere(slot | (generation[slot] << 16),
                sphere.x, sphere.y, sphere.z, sphere.radius)
        end
    end
    for i = 1, #oneTick do
        local sphere = oneTick[i]
        -- a negative id: the marker ids of the persistent spheres are slot and
        -- generation, and this can never be one of them
        script.drawSphere(-i, sphere.x, sphere.y, sphere.z, sphere.radius)
    end
end

--- Forgets every sphere, for a new game.
function spheres.clear()
    used = {}
    generation = {}
    oneTick = {}
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("spheres", spheres)

return spheres
