-- Cmd: the stats commands, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/stats.lua) and is loaded after it.

-- The stat opcodes: each one is a single call, so they are one line each.
local statOps = {
    ADD_MONEY_SPENT_ON_CLOTHES           = stats.moneySpentOnClothes,
    ADD_MONEY_SPENT_ON_WEAPONS           = stats.moneySpentOnWeapons,
    ADD_MONEY_SPENT_ON_PROPERTY          = stats.moneySpentOnProperty,
    ADD_NUMBER_OF_ASSASSINATIONS         = stats.assassinations,
    ADD_PIZZAS_DELIVERED                 = stats.pizzasDelivered,
    ADD_ICE_CREAMS_SOLD                  = stats.iceCreamSold,
    ADD_STORES_KNOCKED_OFF               = stats.storesKnockedOff,
    ADD_BLOOD_RING_KILLS                 = stats.bloodRingKills,
    SET_LONGEST_TIME_IN_BLOOD_RING       = stats.bloodRingTime,
    SET_PROPERTY_AS_OWNED                = stats.propertyOwned,
    SET_TOTAL_NUMBER_OF_KILL_FRENZIES    = stats.totalKillFrenzies,
    SET_TOTAL_NUMBER_OF_MISSIONS         = stats.totalMissions,
    REGISTER_FASTEST_TIME                = stats.fastestTime,
    REGISTER_HIGHEST_SCORE               = stats.highestScore,
    REGISTER_BEST_POSITION               = stats.bestPosition,
    REGISTER_LONGEST_DODO_FLIGHT         = stats.dodoFlight,
    REGISTER_CRIMINAL_CAUGHT             = stats.criminalCaught,
    REGISTER_LIFE_SAVED                  = stats.lifeSaved,
    REGISTER_FIRE_EXTINGUISHED           = stats.fireExtinguished,
    REGISTER_KILL_FRENZY_PASSED          = stats.killFrenzyPassed,
    REGISTER_MISSION_PASSED              = stats.missionPassed,
    REGISTER_ODDJOB_MISSION_PASSED       = stats.missionPassed,
    REGISTER_AMBULANCE_LEVEL             = stats.ambulanceLevel,
    REGISTER_FIRE_LEVEL                  = stats.fireLevel,
    REGISTER_VIGILANTE_LEVEL             = stats.vigilanteLevel,
}

for name, fn in pairs(statOps) do
    cmd[name] = function(...) return fn(...) end
end

-- pickups. The z the script gives may be a 2D position (0 or below the map),
-- which pickups turns into the ground height; a create returns the handle the
-- byte code would have stored.
function cmd.CREATE_MONEY_PICKUP(x, y, z, quantity)
    return pickups.money(x, y, z, quantity)
end

-- The death and arrest report a mission can arm: core/scheduler.lua keeps the
-- flag per thread, and the wasted/busted events feed it.
function cmd.SET_DEATHARREST_STATE(on)
    scheduler.setDeatharrest(on == 1)
end

-- 364 GET_FADING_STATUS: whether a fade is still running.
function cmd.GET_FADING_STATUS()
    return playback.fading()
end
