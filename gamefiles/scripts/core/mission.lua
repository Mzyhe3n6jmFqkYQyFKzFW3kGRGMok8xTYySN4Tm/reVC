---@class MissionContext
--- The object a mission body is given: the waits, the objectives and the
--- failure path of the mission that is running.
---@field def MissionDef
---@field thread thread
---@field blipHandle integer|nil
---@field didPass boolean

---@class MissionDef
---@field id string stable name, what a save holds
---@field title? string shown in the mission list
---@field money? integer paid on a pass
---@field passText? string text key for the passed screen, "M_PASS" by default
---@field failText? string text key for the failed screen, "M_FAIL" by default
---@field body fun(m: MissionContext) the mission, top to bottom
---@field fail? fun(m: MissionContext): string|nil returns a reason to fail

-- Missions written in Lua.
--
-- A mission is one function that runs in its own script thread, so it may wait
-- wherever it likes, and reads top to bottom the way the mission plays:
--
--   local Mission = require("core.mission")
--   local Dialogue = require("core.dialogue")
--
--   Mission.run{
--       id = "old_friend",
--       title = "An Old Friend",
--       money = 100,
--       body = function(m)
--           Dialogue.line("INTRO1", 0)          -- subtitle and sound, in step
--           m:objective("M_OBJ1", 100.0, -200.0, 11.0)
--           m:waitUntil(function() return m:playerInArea(100.0, -200.0, 11.0, 4.0) end)
--           m:passed()
--       end,
--   }
--
-- What the runner does around the body, which a converted script did with
-- opcodes and a loop:
--
--   * declares the engine's on-a-mission flag and sets it, so what the mission
--     creates is mission cleanup's business and `Missions.onMission()` is true;
--   * every wait re-checks the fail conditions, so a dead player fails the
--     mission without every mission writing that check;
--   * a pass pays, plays the tune, shows the passed screen and finishes; a
--     failure shows the failed screen and finishes the same way;
--   * MISSION_HAS_FINISHED runs in this one place, so the entities go.
--
-- The block is a coroutine, so anything that waits (Dialogue.line, m:waitUntil,
-- Playback.fade) is a plain call and the next statement happens after it.

local Scm = require("core.scm")

local Mission = {}

-- The byte code's on-a-mission flag: a variable slot the engine reads to know
-- a mission is running. The main script declares 1252 for it; a Lua mission
-- uses the same one so both kinds agree.
Mission.flagSlot = 1252

local current

local rawWait = wait
-- Every script's wait goes through here. Only the mission thread it belongs to
-- checks anything, so everything else pays one comparison.
-- @param ms integer
function wait(ms)
    rawWait(ms or 0)
    if current ~= nil and current.thread == coroutine.running() then
        current:check()
    end
end

local Ctx = {}
Ctx.__index = Ctx

---@return integer milliseconds, the game clock
function Ctx:now()
    return Cmd.GET_GAME_TIMER()
end

---@param ms integer
function Ctx:wait(ms)
    wait(ms)
end

--- Waits for a condition, and says whether it happened before the timeout (no
--- timeout means it waits as long as it takes).
---@param cond fun(): boolean
---@param timeout? integer milliseconds
---@return boolean
function Ctx:waitUntil(cond, timeout)
    local started = self:now()
    while not cond() do
        if timeout ~= nil and self:now() - started > timeout then
            return false
        end
        wait(0)
    end
    return true
end

--- The failure path: unwinds the body, and the runner does the rest.
---@param reason string
function Ctx:fail(reason)
    error({ mission = self.def.id, failed = true, reason = reason }, 0)
end

-- Called after every wait, and by the runner at the end.
function Ctx:check()
    if not Cmd.IS_PLAYER_PLAYING(0) then
        self:fail("the player is not playing")
    end
    local fail = self.def.fail
    if fail ~= nil then
        local reason = fail(self)
        if reason ~= nil and reason ~= false then
            self:fail(reason)
        end
    end
end

---@param key string text key
function Ctx:help(key)
    Cmd.PRINT_HELP(key)
end

---@param amount integer
function Ctx:money(amount)
    Cmd.ADD_SCORE(0, amount)
end

---@param x number
---@param y number
---@param z number
---@return integer blip
function Ctx:blip(x, y, z)
    self:clearBlip()
    self.blipHandle = Radar.addCoord(x, y, z)
    return self.blipHandle
end

function Ctx:clearBlip()
    if self.blipHandle ~= nil then
        Radar.remove(self.blipHandle)
        self.blipHandle = nil
    end
end

--- The next thing to do: a help line from the text file, and where to go.
---@param key string|nil text key
---@param x? number
---@param y? number
---@param z? number
function Ctx:objective(key, x, y, z)
    if key ~= nil then
        self:help(key)
    end
    if x ~= nil then
        self:blip(x, y, z)
    end
end

--- Whether the player is within radius of a point.
---@param x number
---@param y number
---@param z number
---@param radius number
---@return boolean
function Ctx:playerInArea(x, y, z, radius)
    local px, py, pz = Cmd.GET_PLAYER_COORDINATES(0)
    local dx, dy, dz = px - x, py - y, pz - z
    return dx * dx + dy * dy + dz * dz <= radius * radius
end

--- Ends the mission as passed: pays, and shows the passed screen.
function Ctx:passed()
    local def = self.def
    self:clearBlip()
    self.didPass = true
    if def.money ~= nil and def.money > 0 then
        self:money(def.money)
        Cmd.PRINT_WITH_NUMBER_BIG(def.passText or "M_PASS", def.money, 5000, 1)
    else
        Cmd.REGISTER_MISSION_PASSED(def.passText or "M_PASS")
    end
end

--- Runs a mission: the body runs to the end (or to a failure), then the pass
--- or fail screen, then the mission's entities are taken away.
---@param def MissionDef
function Mission.run(def)
    if current ~= nil then
        error("a mission is already running: " .. tostring(current.def.id), 0)
    end

    local ctx = setmetatable({
        def = def,
        thread = coroutine.running(),
        blipHandle = nil,
        didPass = false,
    }, Ctx)

    current = ctx
    Cmd.DECLARE_MISSION_FLAG(Mission.flagSlot)
    Scm.setInt(Mission.flagSlot, 1)

    local ok, err = pcall(def.body, ctx)

    if ok and ctx.didPass then
        Cmd.PLAY_MISSION_PASSED_TUNE(0)
    elseif not ok then
        if type(err) == "table" and err.failed then
            Cmd.PRINT_BIG(def.failText or "M_FAIL", 4000, 1)
            Cmd.FAIL_CURRENT_MISSION()
            print("mission " .. def.id .. " failed: " .. tostring(err.reason))
        else
            -- a mistake in the mission itself: say so, and fail it rather than
            -- leaving the game on a mission that will never end
            print("mission " .. def.id .. " stopped: " .. tostring(err))
            Cmd.PRINT_BIG(def.failText or "M_FAIL", 4000, 1)
            Cmd.FAIL_CURRENT_MISSION()
        end
    end

    ctx:clearBlip()
    Scm.setInt(Mission.flagSlot, 0)
    current = nil
    Cmd.MISSION_HAS_FINISHED()
end

return Mission
