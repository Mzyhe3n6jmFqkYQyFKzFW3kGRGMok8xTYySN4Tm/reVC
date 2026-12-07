-- wait(ms): give the rest of the frame to the game.
--
-- A script runs in its own coroutine, so waiting is a yield: the value handed
-- out is how long the scheduler should leave the script alone, and the next
-- statement runs when it comes back. Nothing here touches the machine; the
-- game keeps running (and rendering) while a script waits.
--
-- These are the same rules the byte code had:
--
--   wait(0)    -- come back on the next gameplay tick (30 Hz, not the frame)
--   wait(250)  -- after 250 ms of game time, which is rounded up to a tick
--
-- A script that never waits keeps the tick to itself and is stopped by the
-- instruction budget ("script ran too long without yielding").

---@param ms? integer how long to wait, in milliseconds of game time
function wait(ms)
    return coroutine.yield(ms or 0)
end

---@class scheduler
--- The thread list and the waits. The engine calls scheduler.step once per
--- gameplay tick.
scheduler = scheduler or {}

-- The threads, in the order they were started.
local threads = {}

-- The thread that is running now, for the engine (the opcode trace and the
-- mission flag) to know who is asking.
local current = nil

local function now()
    return cmd.GET_GAME_TIMER()
end

--- Starts a coroutine as a script thread.
---@param co thread
---@param name string
---@param mission? boolean
function scheduler.add(co, name, mission)
    threads[#threads + 1] = {
        co = co,
        name = name,
        mission = mission or false,
        wake = 0,
        dead = false,
    }
end

--- The name of the thread that is running, or nil outside one.
---@return string|nil
function scheduler.current()
    return current
end

--- Whether the running thread is a mission script.
---@return boolean
function scheduler.currentIsMission()
    return current ~= nil
end

--- One tick: resume the threads whose wait is over.
--- This is called from C++ (CGame::Process), not from a script: a script that
--- waited here would wait for itself.
---@param ticks integer unused for now, the clock is read here
function scheduler.step(ticks)
    local at = now()
    for i = 1, #threads do
        local thread = threads[i]
        if not thread.dead and at >= thread.wake then
            current = thread.name
            local ok, delay = coroutine.resume(thread.co)
            current = nil
            if not ok then
                print("scripts: " .. thread.name .. ": " .. tostring(delay))
                thread.dead = true
            elseif coroutine.status(thread.co) == "dead" then
                thread.dead = true
            else
                thread.wake = at + (tonumber(delay) or 0)
            end
        end
    end

    -- and drop the finished ones
    local kept = {}
    for i = 1, #threads do
        if not threads[i].dead then
            kept[#kept + 1] = threads[i]
        end
    end
    threads = kept
end

--- The names of the running scripts, for the debug overlay.
---@return string[]
function scheduler.names()
    local names = {}
    for i = 1, #threads do
        names[i] = threads[i].name
    end
    return names
end

--- A traceback for every running thread, for finding a stuck one.
---@return string
function scheduler.trace()
    local out = {}
    for i = 1, #threads do
        local thread = threads[i]
        local place
        if coroutine.status(thread.co) == "suspended" then
            place = debug.traceback(thread.co, nil, 1)
        else
            place = "not running"
        end
        out[#out + 1] = string.format("scripts: %s%s: %s", thread.name,
            thread.mission and " (mission)" or "", place)
    end
    return table.concat(out, "\n")
end

return scheduler
