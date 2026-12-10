-- The clock in the corner of the HUD and the three counters beside it, as the
-- script side sees them.
--
-- The byte code showed a number that lived in its shared variable space: a
-- command pointed the HUD at a variable, and the script wrote "the time left"
-- into that variable. There is no such space on the engine side any more (the
-- scripts' variables are core/vars.lua, which is Lua), so a timer owns the
-- number it shows (src/control/OnscreenTimer.h) and this module is the bridge
-- between the two:
--
--   timers.displayClock(id, value, goingDown, text)
--   timers.displayCounter(id, value, type, text, pos)
--   timers.clearClock(id) / timers.clearCounter(id)
--   timers.freeze(on)
--   timers.shows(id)      -- is a clock or counter showing that variable?
--   timers.value(id)      -- the number on it, or nil
--   timers.setValue(id, value)
--   timers.snapshot() / timers.restore(data)      -- the save section
--
-- `id` is the script's own name for the timer: the slot of the variable it
-- keeps the number in, which is what a converted script passes and what a save
-- stores. It is a stable number, unlike the byte offset into main.scm's space
-- that used to be the key.
--
-- A script that reads or writes the variable a timer shows goes through the
-- timer, for the same reason the byte code had one cell: the clock is counting
-- in that number. core/vars.lua does that, with shows() as the cheap test.

local timers = {}

--- The ids a clock or counter is showing: id -> true. The engine is the owner
--- of the number, and this is only "is there a timer on that id", so that a
--- variable read costs a table lookup and no call.
local shown = {}

---@param id integer
---@return boolean
function timers.shows(id)
    return shown[id] ~= nil
end

---@param id integer
---@return integer|nil the number on the timer, nil when no timer has that id
function timers.value(id)
    return game.onscreenTimerValue(id)
end

---@param id integer
---@param value integer
function timers.setValue(id, value)
    game.setOnscreenTimerValue(id, value)
end

---@param id integer
---@param value integer milliseconds for a clock, a plain number for a counter
---@param goingDown boolean
---@param text string|nil the key of the label, or nil for none
function timers.displayClock(id, value, goingDown, text)
    if text ~= nil then
        game.displayOnscreenTimerWithString(id, goingDown and 1 or 0, text, value)
    else
        game.displayOnscreenTimer(id, goingDown and 1 or 0, value)
    end
    shown[id] = true
end

---@param id integer
---@param value integer
---@param kind integer 0 draws the number, 1 draws a bar (COUNTER_DISPLAY_*)
---@param text string|nil
---@param pos integer 0..2, which of the three rows it is drawn on
function timers.displayCounter(id, value, kind, text, pos)
    if pos > 0 then
        if text ~= nil then
            script.displayNthOnscreenCounterWithString(id, kind, pos + 1, text, value)
        else
            script.displayNthOnscreenCounter(id, kind, pos + 1, value)
        end
    elseif text ~= nil then
        script.displayOnscreenCounterWithString(id, kind, text, value)
    else
        script.displayOnscreenCounter(id, kind, value)
    end
    shown[id] = true
end

---@param id integer
function timers.clearClock(id)
    game.clearOnscreenTimer(id)
    shown[id] = nil
end

---@param id integer
function timers.clearCounter(id)
    script.clearOnscreenCounter(id)
    shown[id] = nil
end

---@param on boolean
function timers.freeze(on)
    game.freezeOnscreenTimer(on and 1 or 0)
end

--- Everything the timers are, for a save: the engine's own table, so there is
--- one shape and it is the shape of the file.
---@return table
function timers.snapshot()
    return game.onscreenTimers()
end

--- Puts the timers a save holds back, and remembers which variables they show,
--- so a script that reads one afterwards reads the clock again. The `shown`
--- table is the script's view: a timer the engine let go (a countdown that
--- reached zero) still answers shows() until something clears it, which only
--- makes reading the slot fall back to its own number.
---@param data table|nil
function timers.restore(data)
    if type(data) ~= "table" then
        data = {}
    end
    game.setOnscreenTimers(data)
    shown = {}
    for _, clock in ipairs(data.clocks or {}) do
        if clock.id ~= nil then
            shown[clock.id] = true
        end
    end
    for _, counter in ipairs(data.counters or {}) do
        if counter.id ~= nil then
            shown[counter.id] = true
        end
    end
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("timers", timers)

return timers
