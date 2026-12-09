---@class missionContext
--- The object a mission body is given: the waits, the objectives and the
--- failure path of the mission that is running.
---@field def missionDef
---@field thread thread
---@field blipHandle integer|nil
---@field didPass boolean
---@field silentPass boolean a pass with no screen, see ctx:finished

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
-- A mission may also end with nothing to show for it, which main.scm does
-- wherever a block only turns a flag over. That is the silent finish:
--
--   m:finished()    -- passed, no tune, no text, no money
--
-- The save keeps it as completed, the same as a pass, so the story offers what
-- comes next; what is missing is the tune, the M_PASS screen, the
-- REGISTER_MISSION_PASSED call and the money. The intro is one of these: it is
-- a cutscene, and the original ends it on the last frame of it.
--
-- What the runner does around the body, which a converted script did with
-- opcodes and a loop:
--
--   * declares the engine's on-a-mission flag and sets it, so what the mission
--     creates is mission cleanup's business and `missions.onMission()` is true;
--   * every wait re-checks the fail conditions, so a dead player fails the
--     mission without every mission writing that check;
--   * a pass pays, plays the tune, shows the passed screen and finishes; a
--     silent finish records the pass and finishes the same way with none of
--     that; a failure shows the failed screen and finishes the same way;
--   * after the mission's own cleanup the world is put back whatever happened
--     to the body, so a mission that leaves the letterbox up or the player
--     frozen cannot strand the player; the restore clears prints too, so it
--     runs before the screen that pass or failure puts up;
--   * MISSION_HAS_FINISHED runs in this one place, so the entities go.
--
-- The block is a coroutine, so anything that waits (dialogue.line, m:waitUntil,
-- playback.fade) is a plain call and the next statement happens after it.

local missions = require("core.missions")
local vars = require("core.vars")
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
    return game.getGameTimer()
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
    if not player.isPlaying(0) then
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
    messages.printHelp(key)
end

---@param amount integer
function ctx:money(amount)
    stats.addScore(0, amount)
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
    local px, py, pz = player.coords(0)
    local dx, dy, dz = px - x, py - y, pz - z
    return dx * dx + dy * dy + dz * dz <= radius * radius
end

--- Ends the mission as passed: pays, and shows the passed screen and the tune.
function ctx:passed()
    local def = self.def
    self:clearBlip()
    self.didPass = true
    if def.money ~= nil and def.money > 0 then
        self:money(def.money)
        -- print_with_number_big: the style comes one lower than the opcode's,
        -- and the numbers the message does not use are -1, as the opcode had them
        messages.printBigWithNumber(def.passText or "M_PASS", 5000, 0,
            def.money, -1, -1, -1, -1, -1)
    else
        -- REGISTER_MISSION_PASSED: the checkpoint is the whole body, and the
        -- opcode's text key is not read by it
        stats.missionPassed()
    end
end

--- Ends the mission as passed with nothing to announce: the pass is the save's
--- business alone.
---
--- The runner records it as completed and offers whatever required it, but it
--- plays no tune, prints no text and pays nothing, which is what the original
--- does where a block is only a cutscene or a flag. A mission that has
--- something to celebrate wants ctx:passed instead.
function ctx:finished()
    self:clearBlip()
    self.didPass = true
    self.silentPass = true
end

-- The world after a mission, whatever became of it: no letterbox, control back
-- with the player, and nothing the mission said left on screen. The engine's
-- own MISSION_HAS_FINISHED undoes some of this, but only what a mission thread
-- did, and a Lua mission is not one; a body that leaves the letterbox up or the
-- player frozen would otherwise strand the player with no way back. Every call
-- here sets a value rather than toggling one, so running it under a body that
-- already restored the same things costs nothing.
local function restoreWorld()
    -- switch_widescreen 0: the bars go, and the argument is a number in the
    -- byte code, so the false is what it meant
    playback.widescreen(false)
    -- A mission run from the console at the frontend has no player to give
    -- control back to, and the call would dereference nil.
    if game.player() ~= nil then
        player.setControl(0, 1)
    end
    messages.clear()
    messages.clearHelp()
end

--- Runs a mission: the body runs to the end (or to a failure), its cleanup and
--- the world restore follow, then the pass or fail screen, then the mission's
--- entities are handed back.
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
        silentPass = false,
    }, ctx)

    current = ctx
    vars.setFlagSlot(mission.flagSlot)
    vars.setInt(mission.flagSlot, 1)
    -- the mission id is in missions.running() while its thread runs, which is
    -- only the thread's own answer; the save's story section says it for
    -- everyone else, so a save made during a mission names the mission
    save.story.mission = def.id
    save.story.phase = "mission"
    game.emit("missionStart")

    local ok, err = pcall(def.body, ctx)
    local passed = ok and ctx.didPass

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

    -- The floor under every mission's own restore: the four things that would
    -- leave the game unplayable if they were the one a body forgot. It runs
    -- here, after the body's cleanup had its say and before the engine's
    -- teardown, so what the body restored stays restored.
    restoreWorld()

    -- Then what the run has to show for itself, and last, because the pass and
    -- fail screens are big messages and the print clear above empties those as
    -- well: a screen printed before it would be gone before a frame of it was
    -- drawn.
    if passed and not ctx.silentPass then
        script.playMissionPassedTune(0)
    elseif not ok then
        if type(err) == "table" and err.failed then
            -- print_big ... 4000 ms 1: the style is one lower, and script.fail
            -- is FAIL_CURRENT_MISSION
            messages.printBig(def.failText or "M_FAIL", 4000, 0)
            script.failCurrentMission()
            print("mission " .. def.id .. " failed: " .. tostring(err.reason))
        else
            -- a mistake in the mission itself: say so, and fail it rather than
            -- leaving the game on a mission that will never end
            print("mission " .. def.id .. " stopped: " .. tostring(err))
            messages.printBig(def.failText or "M_FAIL", 4000, 0)
            script.failCurrentMission()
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
    vars.setInt(mission.flagSlot, 0)
    current = nil
    -- MISSION_HAS_FINISHED: the mission's entities are released, then the
    -- engine's own teardown, which is what the command did
    missions.releaseEntities()
    missions.endEngine()
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("mission", mission)

return mission
