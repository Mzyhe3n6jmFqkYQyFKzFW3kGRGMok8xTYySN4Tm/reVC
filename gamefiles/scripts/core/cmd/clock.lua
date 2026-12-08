-- Cmd: the clock commands, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/clock.lua) and is loaded after it.

-- The clock. GET_TIME_OF_DAY returns both numbers in one go, the way the
-- byte code stored them into two variables.
function cmd.SET_TIME_OF_DAY(hours, minutes)
    clock.set(hours, minutes)
end

function cmd.GET_TIME_OF_DAY()
    return clock.get()
end

function cmd.GET_MINUTES_TO_TIME_OF_DAY(hours, minutes)
    return clock.minutesUntil(hours, minutes)
end

function cmd.STORE_CLOCK()
    clock.store()
end

function cmd.RESTORE_CLOCK()
    clock.restore()
end

-- 439 FORCE_WEATHER_NOW: the weather the game switches to at once, which is
-- game.weather with a type (CWeather::ForceWeatherNow, the same call).
function cmd.FORCE_WEATHER_NOW(newWeather)
    game.weather(newWeather)
end
