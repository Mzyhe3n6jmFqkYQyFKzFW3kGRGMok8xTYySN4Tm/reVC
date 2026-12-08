-- The stateful car checks a script can add, as Lua.
--
--   ADD_STUCK_CAR_CHECK          addStuck(handle, radius, time)
--   REMOVE_STUCK_CAR_CHECK       removeStuck(handle)
--   IS_CAR_STUCK                 isStuck(handle)
--   ADD_UPSIDEDOWN_CAR_CHECK     addUpsideDown(handle)
--   REMOVE_UPSIDEDOWN_CAR_CHECK  removeUpsideDown(handle)
--   IS_CAR_STUCK_ON_ROOF         isUpsideDownForAWhile(handle)
--
-- A car being somewhere or being on its roof is physics; whether a script cares
-- is script state, so the lists are here and the engine only answers what a car
-- is doing (vehicles.exists, the car's position, its up vector, its move and
-- turn speeds). IS_CAR_UPSIDEDOWN stays an opcode: it asks the car once and
-- keeps nothing.
--
-- Both lists are the C++ check's, slot for slot: a fixed array (16 stuck, 6
-- upside down), filled from the lowest free slot, and a question answered by
-- the first slot that names the car. Adding the same car twice really adds it
-- twice; the C++ check did not merge them either.
--
-- A slot whose car is gone is dropped on the next step, which is what the C++
-- check did: it reset the slot in its own step, so a question about the handle
-- answered false from then on.

vehiclechecks = vehiclechecks or {}

local MAX_STUCK = 16
local MAX_UPSIDE_DOWN = 6

-- CUpsideDownCarCheck: on the roof is an up vector pointing down, and "for a
-- while" is that plus being neither moved nor turned, all three for at least a
-- second.
local UP_THRESHOLD = -0.97
local MOVE_SPEED_THRESHOLD = 0.01
local TURN_SPEED_THRESHOLD = 0.02
local UPSIDE_DOWN_TIME = 1000

-- one entry per slot: where the car was at the last check and when that was.
-- The check runs once its own period is over, not every tick.
local stuck = {}

-- one entry per slot: how long the car has been on its roof, in milliseconds.
local upsideDown = {}

--- The game's clock, the number the C++ check read itself. GET_GAME_TIMER is
--- that clock and is not ported, so this is the generated opcode.
---@return integer
local function now()
    return cmd.GET_GAME_TIMER()
end

---@param v { x: number, y: number, z: number }
---@return number
local function magnitude(v)
    return math.sqrt(v.x * v.x + v.y * v.y + v.z * v.z)
end

--- Is this car on its roof and still, the test CUpsideDownCarCheck made.
---@param handle integer
---@return boolean
local function isUpsideDown(handle)
    local car = game.vehicle(handle)
    return car:getUp().z <= UP_THRESHOLD
        and magnitude(car:getSpeed()) < MOVE_SPEED_THRESHOLD
        and magnitude(car:getTurnSpeed()) < TURN_SPEED_THRESHOLD
end

--- The lowest slot that holds no car. The engine looked for a slot whose
--- vehicle index was not -1, so a slot a dead handle filled is free again.
---@param list table
---@param count integer
---@return integer|nil
local function freeSlot(list, count)
    for i = 1, count do
        local check = list[i]
        if check == nil or check.vehicle < 0 then
            return i
        end
    end
    return nil
end

--- ADD_STUCK_CAR_CHECK: the car is stuck when it has moved less than the radius
--- in the period the script gives. A handle that names no car adds nothing.
---@param handle integer
---@param radius number metres
---@param period integer milliseconds between checks
function vehiclechecks.addStuck(handle, radius, period)
    -- the opcode checked the car existed before it added it
    if not vehicles.exists(handle) then
        return
    end
    local slot = freeSlot(stuck, MAX_STUCK)
    if slot == nil then
        return
    end
    local p = game.vehicle(handle):getPosition()
    stuck[slot] = {
        vehicle = handle,
        x = p.x,
        y = p.y,
        z = p.z,
        radius = radius,
        period = period,
        checked = now(),
        stuck = false,
    }
end

---@param handle integer
function vehiclechecks.removeStuck(handle)
    for i = 1, MAX_STUCK do
        local check = stuck[i]
        if check ~= nil and check.vehicle == handle then
            stuck[i] = nil
        end
    end
end

--- IS_CAR_STUCK: whether the first check on this car has seen it stay put.
---@param handle integer
---@return boolean
function vehiclechecks.isStuck(handle)
    for i = 1, MAX_STUCK do
        local check = stuck[i]
        if check ~= nil and check.vehicle == handle then
            return check.stuck
        end
    end
    return false
end

--- ADD_UPSIDEDOWN_CAR_CHECK. The C++ check took the handle as it came, so a
--- handle that names nothing is added and dropped on the next step.
---@param handle integer
function vehiclechecks.addUpsideDown(handle)
    local slot = freeSlot(upsideDown, MAX_UPSIDE_DOWN)
    if slot == nil then
        return
    end
    upsideDown[slot] = { vehicle = handle, timer = 0 }
end

---@param handle integer
function vehiclechecks.removeUpsideDown(handle)
    for i = 1, MAX_UPSIDE_DOWN do
        local check = upsideDown[i]
        if check ~= nil and check.vehicle == handle then
            upsideDown[i] = nil
        end
    end
end

--- IS_CAR_STUCK_ON_ROOF: whether the first check on this car has counted more
--- than a second of it being on its roof.
---@param handle integer
---@return boolean
function vehiclechecks.isUpsideDownForAWhile(handle)
    for i = 1, MAX_UPSIDE_DOWN do
        local check = upsideDown[i]
        if check ~= nil and check.vehicle == handle then
            return check.timer > UPSIDE_DOWN_TIME
        end
    end
    return false
end

--- One step for both lists. Called from C++ (CTheScripts::Process) with the
--- game's clock and the length of the tick in milliseconds: the two numbers the
--- C++ checks read themselves, so the timers keep counting what they counted.
---@param clock integer milliseconds
---@param step integer milliseconds
function vehiclechecks.tick(clock, step)
    for i = 1, MAX_STUCK do
        local check = stuck[i]
        -- a check runs once its own period is over, not every tick
        if check ~= nil and check.vehicle >= 0 and clock > check.period + check.checked then
            if not vehicles.exists(check.vehicle) then
                stuck[i] = nil
            else
                local p = game.vehicle(check.vehicle):getPosition()
                local dx, dy, dz = p.x - check.x, p.y - check.y, p.z - check.z
                check.stuck = math.sqrt(dx * dx + dy * dy + dz * dz) < check.radius
                check.x, check.y, check.z = p.x, p.y, p.z
                check.checked = clock
            end
        end
    end

    for i = 1, MAX_UPSIDE_DOWN do
        local check = upsideDown[i]
        if check ~= nil then
            if not vehicles.exists(check.vehicle) then
                upsideDown[i] = nil
            elseif isUpsideDown(check.vehicle) then
                check.timer = check.timer + step
            else
                check.timer = 0
            end
        end
    end
end

--- Forgets both lists: a new game, or the end of a mission, which the byte
--- code's checks were reset by as well.
function vehiclechecks.reset()
    stuck = {}
    upsideDown = {}
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("vehiclechecks", vehiclechecks)

return vehiclechecks
