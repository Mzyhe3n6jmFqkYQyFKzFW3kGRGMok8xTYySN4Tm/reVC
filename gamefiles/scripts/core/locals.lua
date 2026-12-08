-- The local variable table of a converted script.
--
-- A script's own locals are plain slots, except two: TIMERA and TIMERB (16 and
-- 17) are not the script's to keep. The byte code's runner added the frame
-- time to them every frame, and scripts wait on them ("until TIMERB >= 30000"),
-- so a table that only the script writes would leave them at zero and the
-- script would wait forever. Those two go to the running thread's timers.

local locals = {}

local TIMER_A = 16
local TIMER_B = 17
-- The byte code's script has sixteen ordinary local slots and clears them all
-- at start, so a slot a script has not written yet reads as 0, not nil.
local LOCAL_COUNT = 16

function locals.new()
    return setmetatable({}, {
        __index = function(_, key)
            if key == TIMER_A then return scheduler.timer(0) end
            if key == TIMER_B then return scheduler.timer(1) end
            if type(key) == "number" and key >= 0 and key < LOCAL_COUNT then return 0 end
            return nil
        end,
        __newindex = function(table, key, value)
            if key == TIMER_A then
                scheduler.setTimer(0, value)
            elseif key == TIMER_B then
                scheduler.setTimer(1, value)
            else
                rawset(table, key, value)
            end
        end,
    })
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("locals", locals)

return locals
