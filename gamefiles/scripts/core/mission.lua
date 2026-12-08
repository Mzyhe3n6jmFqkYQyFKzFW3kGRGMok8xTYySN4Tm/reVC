---@class missionContext
--- The object a mission body is given: the waits, the objectives and the
--- failure path of the mission that is running.
---@field def missionDef
---@field thread thread
---@field blipHandle integer|nil
---@field didPass boolean

---@class missionDef
---@field id string stable name, what a save holds
---@field title? string shown in the mission list
---@field money? integer paid on a pass
---@field passText? string text key for the passed screen, "M_PASS" by default
---@field failText? string text key for the failed screen, "M_FAIL" by default
---@field body fun(m: missionContext) the mission, top to bottom
---@field fail? fun(m: missionContext): string|nil returns a reason to fail
---@field cleanup? fun(m: missionContext) the undo, run on a pass and on a failure

-- missions written in Lua.
--
-- A mission is one function that runs in its own script thread, so it may wait
-- wherever it likes, and reads top to bottom the way the mission plays:
--
--   local mission = require("core.mission")
--   local dialogue = require("core.dialogue")
--
--   mission.run{
--       id = "old_friend",
--       title = "An Old Friend",
--       money = 100,
--       body = function(m)
--           dialogue.line("INTRO1", 0)          -- subtitle and sound, in step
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
--     creates is mission cleanup's business and `missions.onMission()` is true;
--   * every wait re-checks the fail conditions, so a dead player fails the
--     mission without every mission writing that check;
--   * a pass pays, plays the tune, shows the passed screen and finishes; a
--     failure shows the failed screen and finishes the same way;
--   * MISSION_HAS_FINISHED runs in this one place, so the entities go.
--
-- The block is a coroutine, so anything that waits (dialogue.line, m:waitUntil,
-- playback.fade) is a plain call and the next statement happens after it.

local scm = require("core.scm")
local save = require("core.save")

local mission = {}

-- The byte code's on-a-mission flag: a variable slot the engine reads to know
-- a mission is running. The main script declares 1252 for it; a Lua mission
-- uses the same one so both kinds agree.
mission.flagSlot = 1252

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

local ctx = {}
ctx.__index = ctx

---@return integer milliseconds, the game clock
function ctx:now()
    return cmd.GET_GAME_TIMER()
end

---@param ms integer
function ctx:wait(ms)
    wait(ms)
end

--- Waits for a condition, and says whether it happened before the timeout (no
--- timeout means it waits as long as it takes).
---@param cond fun(): boolean
---@param timeout? integer milliseconds
---@return boolean
function ctx:waitUntil(cond, timeout)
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
function ctx:fail(reason)
    error({ mission = self.def.id, failed = true, reason = reason }, 0)
end

-- Called after every wait, and by the runner at the end.
function ctx:check()
    if not cmd.IS_PLAYER_PLAYING(0) then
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
function ctx:help(key)
    cmd.PRINT_HELP(key)
end

---@param amount integer
function ctx:money(amount)
    cmd.ADD_SCORE(0, amount)
end

---@param x number
---@param y number
---@param z number
---@return integer blip
function ctx:blip(x, y, z)
    self:clearBlip()
    self.blipHandle = radar.addCoord(x, y, z)
    return self.blipHandle
end

function ctx:clearBlip()
    if self.blipHandle ~= nil then
        radar.remove(self.blipHandle)
        self.blipHandle = nil
    end
end

--- The next thing to do: a help line from the text file, and where to go.
---@param key string|nil text key
---@param x? number
---@param y? number
---@param z? number
function ctx:objective(key, x, y, z)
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
function ctx:playerInArea(x, y, z, radius)
    local px, py, pz = cmd.GET_PLAYER_COORDINATES(0)
    local dx, dy, dz = px - x, py - y, pz - z
    return dx * dx + dy * dy + dz * dz <= radius * radius
end

--- Ends the mission as passed: pays, and shows the passed screen.
function ctx:passed()
    local def = self.def
    self:clearBlip()
    self.didPass = true
    if def.money ~= nil and def.money > 0 then
        self:money(def.money)
        cmd.PRINT_WITH_NUMBER_BIG(def.passText or "M_PASS", def.money, 5000, 1)
    else
        cmd.REGISTER_MISSION_PASSED(def.passText or "M_PASS")
    end
end

--- Runs a mission: the body runs to the end (or to a failure), then the pass
--- or fail screen, then the mission's entities are handed back.
---@param def missionDef
function mission.run(def)
    -- One mission at a time. A converted mission is a mission thread the same
    -- way, so this refusal covers the story running when a Lua mission is
    -- started on top of it, which would end with the engine's global teardown
    -- resetting the state of the mission that was already there.
    local running = scheduler.otherMission()
    if running == nil and current ~= nil then
        running = tostring(current.def.id)
    end
    if running ~= nil then
        error("a mission is already running: " .. running, 0)
    end

    local ctx = setmetatable({
        def = def,
        thread = coroutine.running(),
        blipHandle = nil,
        didPass = false,
    }, ctx)

    current = ctx
    cmd.DECLARE_MISSION_FLAG(mission.flagSlot)
    scm.setInt(mission.flagSlot, 1)
    -- the mission id is in missions.running() while its thread runs, which is
    -- only the thread's own answer; the save's story section says it for
    -- everyone else, so a save made during a mission names the mission
    save.story.mission = def.id
    save.story.phase = "mission"
    game.emit("missionStart")

    local ok, err = pcall(def.body, ctx)
    local passed = ok and ctx.didPass

    if passed then
        cmd.PLAY_MISSION_PASSED_TUNE(0)
    elseif not ok then
        if type(err) == "table" and err.failed then
            cmd.PRINT_BIG(def.failText or "M_FAIL", 4000, 1)
            cmd.FAIL_CURRENT_MISSION()
            print("mission " .. def.id .. " failed: " .. tostring(err.reason))
        else
            -- a mistake in the mission itself: say so, and fail it rather than
            -- leaving the game on a mission that will never end
            print("mission " .. def.id .. " stopped: " .. tostring(err))
            cmd.PRINT_BIG(def.failText or "M_FAIL", 4000, 1)
            cmd.FAIL_CURRENT_MISSION()
        end
    end

    -- The mission's own undo, and it runs whether the body passed or failed: a
    -- body that fails part-way has not reached its last lines, and what it did
    -- to the world (control, visibility, streaming) would stay done. A cleanup
    -- that is safe to run twice lets the body do it in place and still have the
    -- failure path covered.
    if def.cleanup ~= nil then
        local cleaned, why = pcall(def.cleanup, ctx)
        if not cleaned then
            print("mission " .. def.id .. " cleanup: " .. tostring(why))
        end
    end

    -- the mission is over for the save as well, and before the event says so:
    -- what a save keeps is that it was passed, not the script that ran it. A
    -- lost attempt is remembered too, and it is what keeps the mission on
    -- offer: the story offers a failed mission again, the way main.scm leaves
    -- $passed_<name> at 0 and its contact point up. A pass already earned is
    -- never taken away by a later attempt.
    if passed then
        save.story.completed[def.id] = true
        save.story.failed[def.id] = nil
    elseif not save.story.completed[def.id] then
        save.story.failed[def.id] = true
    end
    save.story.mission = nil
    save.story.phase = "free"
    game.emit("missionEnd")
    ctx:clearBlip()
    scm.setInt(mission.flagSlot, 0)
    current = nil
    cmd.MISSION_HAS_FINISHED()
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("mission", mission)

return mission
