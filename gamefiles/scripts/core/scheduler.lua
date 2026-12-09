-- The thread list and the waits, in Lua.
--
-- A script runs in its own coroutine. `wait(ms)` yields the milliseconds, and
-- this file resumes the thread when they are over; the engine calls
-- scheduler.step() once per gameplay tick (CGame::Process) and nothing in C++
-- keeps a thread list any more.
--
-- The same rules the byte code had:
--
--   wait(0)    -- come back on the next gameplay tick (30 Hz, not the frame)
--   wait(250)  -- after 250 ms of game time, rounded up to a tick
--
-- TIMERA and TIMERB (local slots 16 and 17) are kept per thread here as well.

---@class scheduler
scheduler = scheduler or {}

---@param ms? integer how long to wait, in milliseconds of game time
function wait(ms)
    return coroutine.yield(ms or 0)
end

local threads = {}
local current = nil
-- The source the running thread belongs to: "game" for the engine's own
-- scripts, the mod's folder name for a mod's. A thread started from Lua
-- inherits it, so a mod's own loops belong to the mod and a reload of that mod
-- stops them and nothing else.
local currentSource = "game"

-- The deatharrest flag a script can ask about: the byte code set it on a
-- thread when the player died or was arrested, and the mission's loop then
-- cleaned up and failed. The kill is an event now, so the counter is kept here
-- and each thread notes the count it has seen.
local deaths = 0
game.on("wasted", function() deaths = deaths + 1 end)
game.on("busted", function() deaths = deaths + 1 end)

local function newThread(fn, name, mission, at, source)
    return {
        -- the error handler keeps the traceback: the message alone names the
        -- error but not the line, and a converted mission is one long chunk
        co = coroutine.create(function(...)
            local ok, err = xpcall(fn, debug.traceback, ...)
            if not ok then
                error(err, 0)
            end
        end),
        name = name,
        mission = mission and true or false,
        source = source or "game",
        wake = 0,
        dead = false,
        timer = { 0, 0 },
        timerAt = at,
        deathEnabled = true,
        deathSeen = deaths,
        deathExecuted = false,
    }
end

local function now()
    return game.getGameTimer()
end

-- Resumes one thread and records when it wants to run again.
local function resume(thread, at)
    -- The death happened while some script was waiting: that script has not
    -- seen it yet, and this is the first time it runs since.
    if thread.deathEnabled and deaths ~= thread.deathSeen then
        thread.deathExecuted = true
        thread.deathSeen = deaths
        thread.deathEnabled = false
    end

    local previous = current
    local previousSource = currentSource
    current = thread
    currentSource = thread.source

    -- TIMERA/TIMERB grow with game time, including the wait
    local elapsed = at - thread.timerAt
    thread.timer[1] = thread.timer[1] + elapsed
    thread.timer[2] = thread.timer[2] + elapsed
    thread.timerAt = at

    script.enter(thread.name, thread.mission)
    local ok, delay = coroutine.resume(thread.co)
    script.leave()
    current = previous
    currentSource = previousSource

    if not ok then
        -- A thread that raised dies here. It goes the way every error does:
        -- the log, the console in red and the toast, so a mission that failed
        -- is not one grey line among the prints.
        game.luaError("scripts: " .. thread.name, tostring(delay))
        thread.dead = true
    elseif coroutine.status(thread.co) == "dead" then
        thread.dead = true
    else
        thread.wake = at + (tonumber(delay) or 0)
    end
end

--- Starts a compiled chunk as a script thread.
---@param fn function
---@param name string
---@param mission boolean
---@param immediate boolean run it now, up to its first wait
---@param source? string the source it belongs to, "game" when left out
---@return boolean started
function scheduler.start(fn, name, mission, immediate, source)
    local at = now()
    local thread = newThread(fn, name, mission, at, source or currentSource)
    threads[#threads + 1] = thread
    if immediate then
        resume(thread, at)
    end
    return true
end

--- Starts a function as a thread, called with one argument. This is how a
--- hook runs: the event fires, and the function gets the argument.
---@param fn function
---@param name string
---@param argument string|nil
---@param source? string the source it belongs to, "game" when left out
function scheduler.startFunction(fn, name, argument, source)
    local at = now()
    threads[#threads + 1] = newThread(function()
        return fn(argument)
    end, name, false, at, source or currentSource)
end

--- One tick: resume the threads whose wait is over.
--- Called from C++ (CGame::Process), never from a script.
function scheduler.step()
    local at = now()
    -- The list is walked as a copy: a thread that stops another one while it
    -- runs (a story stopping a watcher) must not shorten the list under this
    -- loop. A thread the stoppers took away is marked dead, so a copy that
    -- still holds it does not run it.
    local running = {}
    for i = 1, #threads do
        running[i] = threads[i]
    end
    for i = 1, #running do
        local thread = running[i]
        if not thread.dead and at >= thread.wake then
            resume(thread, at)
        end
    end

    local kept = {}
    for i = 1, #threads do
        if not threads[i].dead then
            kept[#kept + 1] = threads[i]
        end
    end
    threads = kept
end

--- The byte code's SET_DEATHARREST_STATE: arm or disarm the death/arrest
--- report of the thread running now. Arming starts a fresh count, so a death
--- from before it is not reported.
---@param on boolean
function scheduler.setDeatharrest(on)
    if current == nil then
        return
    end
    current.deathEnabled = on and true or false
    if current.deathEnabled then
        current.deathExecuted = false
        current.deathSeen = deaths
    end
end

--- The byte code's HAS_DEATHARREST_BEEN_EXECUTED, for the thread running now.
---@return boolean
function scheduler.deatharrestExecuted()
    return current ~= nil and current.deathExecuted == true
end

--- Stops a thread by name, or every thread when the name is nil.
---@param name? string
function scheduler.stop(name)
    for i = #threads, 1, -1 do
        if name == nil or threads[i].name == name then
            threads[i].dead = true
            table.remove(threads, i)
            if name ~= nil then
                return
            end
        end
    end
end

--- Stops the threads a script started (names beginning "lua:") and leaves the
--- manifest's own entries alone.
function scheduler.stopStarted()
    for i = #threads, 1, -1 do
        if string.sub(threads[i].name, 1, 4) == "lua:" then
            threads[i].dead = true
            table.remove(threads, i)
        end
    end
end

function scheduler.stopAll()
    for i = 1, #threads do
        threads[i].dead = true
    end
    threads = {}
end

--- Stops every thread one source started. A mod reload calls this for its own
--- source, so the threads of the other mods and of the game keep running.
---@param source string
function scheduler.stopSource(source)
    for i = #threads, 1, -1 do
        if threads[i].source == source then
            threads[i].dead = true
            table.remove(threads, i)
        end
    end
end

---@return integer
function scheduler.count()
    return #threads
end

---@param index integer
---@return string|nil
function scheduler.nameAt(index)
    local thread = threads[index + 1]
    return thread and thread.name or nil
end

--- The name a script gave itself (SCRIPT_NAME), kept next to the thread's own
--- name so stopping it by that name is possible without renaming the thread the
--- engine reports.
---@param name string
function scheduler.setName(name)
    if current ~= nil then
        current.scmName = name
    end
end

--- Stops every thread named the way SCRIPT_NAME named it, or by its file name.
---@param name string
function scheduler.stopByName(name)
    for i = #threads, 1, -1 do
        local thread = threads[i]
        if thread.scmName == name or thread.name == name then
            thread.dead = true
            table.remove(threads, i)
        end
    end
end

--- Whether a thread of this name is running now. What a caller that keeps a
--- thread by name asks before starting it: start if not already running, which
--- is what makes a story's call safe to repeat every tick.
---@param name string
---@return boolean
function scheduler.running(name)
    for i = 1, #threads do
        local thread = threads[i]
        if not thread.dead and (thread.name == name or thread.scmName == name) then
            return true
        end
    end
    return false
end

--- The name of a mission thread that is running, other than the caller's own.--- A mission is one at a time, and this is what mission.lua asks before it
--- starts another one; a converted mission counts too, because it is a mission
--- thread the same way.
---@return string|nil
function scheduler.otherMission()
    local co = coroutine.running()
    for i = 1, #threads do
        local thread = threads[i]
        if thread.mission and not thread.dead and thread.co ~= co then
            return thread.name
        end
    end
    return nil
end

--- TIMERA/TIMERB of the thread that is running.
---@param which integer 0 is TIMERA, 1 is TIMERB
---@return number
function scheduler.timer(which)
    if current == nil then
        return 0
    end
    return current.timer[which + 1] + (now() - current.timerAt)
end

---@param which integer
---@param value number
function scheduler.setTimer(which, value)
    if current == nil then
        return
    end
    current.timer[which + 1] = value
    current.timerAt = now()
end

--- A traceback for every running thread, printed one line at a time: a single
--- string of fifty tracebacks is long enough to overrun the log buffer.
function scheduler.trace()
    for i = 1, #threads do
        local thread = threads[i]
        local place
        if coroutine.status(thread.co) == "suspended" then
            place = debug.traceback(thread.co, nil, 1)
        else
            place = "not started"
        end
        print(string.format("scripts: %s%s: %s", thread.name,
            thread.mission and " (mission)" or "", place))
    end
end

--- One line per thread, for the dump command.
function scheduler.dump()
    for i = 1, #threads do
        print(string.format("scripts: %2d %s%s", i, threads[i].name,
            threads[i].mission and " (mission)" or ""))
    end
    print(string.format("scripts: %d running", #threads))
end

-- The two things a mod's scripts need before they can require anything: the
-- wait they yield with, and the thread list they start threads on. They go into
-- the shared layer, which every environment reads through to.
mod.export("wait", wait)
mod.export("scheduler", scheduler)

return scheduler
