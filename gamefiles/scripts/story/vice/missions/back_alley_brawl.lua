-- Back Alley Brawl: mission 4 of the Vice City story, main.scm's :LAWYER2 block
-- (data/main.txt line 33559 through :LAWYER2_13398), written out top to bottom.
-- Every step keeps the SCM line it came from next to it, so the two can be read
-- side by side.
--
--   local back_alley_brawl = require("story.vice.missions.back_alley_brawl")
--   back_alley_brawl.start()
--
-- starts it on its own; from a story, `start()` runs the mission in the caller's
-- thread instead. story/vice/main.lua has it in its programme:
--
--   vice:mission{
--       id = "LAWYER2",                  -- script_name 'LAWYER2'
--       requires = "LAWYER1",            -- $passed_LAW1_The_Party = 1
--       watch = "LAW2",                  -- script_name 'LAW2'
--       intro = "LAW_2",                 -- print_big 'LAW_2' 15000 ms 2
--       contact = { x = 119.2, y = -826.9, z = 9.7,     -- $456 $457 $458
--                   radius = { 1.2, 1.2, 2.0 },         -- radius 1.2 1.2 2.0
--                   icon = 9 },                         -- $417 = 9
--       start = back_alley_brawl.start,
--   }
--
-- The contact point is the lawyer's office door, the same box and the same
-- blip The Party used: :LAW2 watches $456..$458 (main.txt line 885) and names
-- no icon of its own, and :LAWYER1_12177 never removes $223, the blip the
-- hotel's teardown left on the map at that point with sprite $417 = 9
-- (main.txt lines 485-486). The blip at 491.0 -77.7 10.4 with sprite $418 = 8
-- is Death Row's contact point (:KEN1, main.txt line 1309), not this one.
--
-- The mission is three cutscenes, one fight and two drives:
--
--   * Ken's office, the LAW_2A cutscene. It leaves the player at the office
--     door, on his own, with LAW2_6 and a checkpoint at the Malibu Club. The
--     club's back door is opened here, before he arrives, the way
--     :LAWYER2_1355 does it.
--   * The club's alley: arrive at 491.0 -77.7 (on a bike if the player brought
--     one - it is parked out of the way for him), the camera beat, the door
--     closed behind him, and the LAW_2B cutscene with Kent Paul. Then LAW2_7
--     sends him to the chef on Ocean Drive.
--   * The chef ($2125) is on the phone and turns on the player when he is hit
--     or when the player comes within 8 metres of him. Once he is dead his
--     cleaver (pickup model 258) is the objective, and picking it up gives the
--     player the phone (LAW2_12).
--   * The LAW_2C cutscene: Lance, the three chefs behind him, and the player's
--     Colt Python. Then the drive with Lance as the passenger, the Ammu-Nation
--     stop, and the drive back to the hotel that ends the mission.
--
-- The two markers the old conversion added every frame were the club
-- checkpoint (ADD_BLIP_FOR_COORD at $513..$515, :LAWYER2_1506) and the chef's
-- blip (ADD_BLIP_FOR_CHAR $19, :LAWYER2_3837's loop). Every blip this mission
-- owns is created once, by the line that creates it in the SCM, and taken off
-- the map by `blips.drop` before it is replaced or by `blips.clearAll` on the
-- way out: 15@ the club checkpoint, $19 the chef, 11@ the pickup, 4@ the
-- objective, $57 Lance and $2139 his car. No wait loop here adds a blip.
--
-- Everything the SCM did that this build has no Lua route for is called out in
-- a comment where it used to be, and the mission stays playable without it:
--   * `switch_car_generator $1832 cars_to_generate_to 0` (:LAWYER2_9242) and
--     `... 101` (:LAWYER2_13398): $1832 is a generator :INITIAL made with
--     CREATE_CAR_GENERATOR, and :INITIAL is not part of this story, so there is
--     no index to pass - SWITCH_CAR_GENERATOR takes one into
--     CCarGeneratorArray and answers anything out of range with an error.
--   * `stop_char_looking $853` (:LAWYER2_10371): $853 is the Ammu-Nation clerk
--     a shop script makes at -62.5 -1485.1 9.6 (main.txt line 8202). That
--     script is not ported, so there is no handle here.
--   * `$993`, `$986`, `$1011` and `$1012`: the flags the SCM's 'SHIT' script
--     reads to know which version of the club's back door is up. There is no
--     'SHIT' script here; the door object is this mission's own (see
--     `setClubDoor`).
--   * `dont_remove_object $1013`: the door is deleted by this mission's own
--     cleanup, so nothing has to be kept back from mission cleanup.
--   * `$2146 = get_car_heading $26` (:LAWYER2_12068) and `14@ += 1`
--     (:LAWYER2_8789): a heading and a kill count that nothing in the block
--     ever reads.
--   * `start_new_script @LAW3` and `$passed_LAW2_Back_Alley_Brawl = 1`: the
--     hand-over to the next contact is the story's (core/campaign.lua offers
--     LAWYER3 once LAWYER2 is passed, and a mission must not start another one
--     from its own teardown), and the pass flag is what core/mission.lua
--     records for the save.
--   * `play_mission_passed_tune 1` and `register_mission_passed 'LAW_2'`: the
--     pass path in core/mission.lua plays tune 0 and registers its own default
--     text, so the ones the SCM names are not repeated here.

local mission = require("core.mission")
local cutscene = require("core.cutscene")

--[[--------------------------------------------------------------------------
    Ken's office: LAW_2A

    The set and where the player is left standing are half the map apart in the
    SCM's data - the scene is staged at 140.6 -1367.4 while the player is put
    at the office door at 119.0 -826.8 - and both are used as given. The offset
    is the one the SCM set for the scene.
--------------------------------------------------------------------------]]

local OFFICE = {
    scene = { 140.6, -1367.4, 13.1 },
    offset = { 141.441, -1366.722, 12.163 },
    door = { 119.0, -826.8, 9.8 },
    doorHeading = 60.0,
    clearRadius = 0.5,
    -- the street the set is put away for, once the cutscene is over
    street = { 117.1, -825.6, 9.8 },
    areaVisible = 6,
    cutscene = "LAW_2A",

    chars = {
        { 1, "CSPLAY" },                  -- Tommy, in his cutscene clothes
        { 2, "CSKEN" },                   -- Ken
    },
    models = {
        { 295, "LWCHARA" },               -- the two clients
        { 296, "LWCHARB" },
        { 297, "LCFAN" },                 -- the office fan
        { 298, "LAWDOOR" },               -- the office door
    },

    -- The cast in the order the SCM created it. The fan turns all through the
    -- scene, so its animation loops (the third field).
    cast = {
        { 109, "CSPLAY" },
        { 110, "CSKEN" },
        { 295, "LWCHARA" },
        { 296, "LWCHARB" },
        { 297, "LCFAN", true },
        { 298, "LAWDOOR" },
    },

    -- The lines, each at the millisecond the SCM waited for: LAW2_A at 987,
    -- then LAW2_B at 6800, and so on to LAW2_K at 31266.
    lines = {
        { 987, "LAW2_A" },
        { 6800, "LAW2_B" },
        { 11088, "LAW2_C" },
        { 12888, "LAW2_D" },
        { 14496, "LAW2_E" },
        { 17164, "LAW2_F" },
        { 18793, "LAW2_G" },
        { 22223, "LAW2_H" },
        { 25376, "LAW2_I" },
        { 28768, "LAW2_J" },
        { 31266, "LAW2_K" },
    },
    -- the SCM's last two waits: the subtitles clear at 32433, the fade at 33422
    clearLinesAt = 32433,
    fadeOutAt = 33422,
}

--[[--------------------------------------------------------------------------
    The Malibu Club's back alley, and LAW_2B
--------------------------------------------------------------------------]]

local CLUB = {
    -- $513..$515: the checkpoint that sends the player here, and the box the
    -- SCM asked about at 491.0 -77.7 10.4 (radius 2.0 2.0 3.0).
    blip = { 488.6, -75.4, 10.4 },
    check = { 491.0, -77.7, 10.4 },
    radius = { 2.0, 2.0, 3.0 },

    -- $1013: the club's back door, #OD_CLBDR_OPEN (-20) or #OD_CLBDR_CLOSE
    -- (-25), by their object-table slots (main.txt lines 22 and 27).
    door = { 490.34, -77.017, 11.598 },
    doorOpen = -20,
    doorClosed = -25,

    -- The camera the bike is parked under, and where the player goes on foot.
    cam = { 502.203, -95.118, 10.771 },
    look = { 501.811, -94.212, 10.93 },
    bikePark = { 496.3, -82.8, 9.0 },
    bikeHeading = 116.6,
    stand = { 493.2, -79.7, 10.4 },
    standHeading = 58.0,
    walk = { 487.8, -74.3 },

    -- The LAW_2B set: the club itself, and the player staged at its door.
    scene = { 476.972, -65.499, 8.943 },
    sceneRadius = 15.0,
    stage = { 493.1, -82.4, 9.8 },
    stageHeading = 220.0,
    clearRadius = 1.0,
    areaVisible = 17,
    cutscene = "LAW_2B",
    card = "BEACH3",

    chars = {
        { 1, "CSPLAY" },
        { 2, "CSKENT" },                  -- Kent Paul
        { 3, "BOUNCA" },                  -- the bouncer
        { 4, "FLOOZYB" },                 -- the girl at the bar
    },
    cast = {
        { 109, "CSPLAY" },
        { 110, "CSKENT" },
        { 111, "BOUNCA" },
        { 112, "FLOOZYB" },
    },

    -- LAW2B_A at 1018 through LAW2B_W at 64355, in the SCM's own order (B
    -- before D, C after).
    lines = {
        { 1018, "LAW2B_A" },
        { 2526, "LAW2B_B" },
        { 5339, "LAW2B_D" },
        { 9000, "LAW2B_C" },
        { 11311, "LAW2B_E" },
        { 12536, "LAW2B_F" },
        { 14601, "LAW2B_G" },
        { 16228, "LAW2B_H" },
        { 18290, "LAW2B_I" },
        { 20060, "LAW2B_J" },
        { 23582, "LAW2B_K" },
        { 31000, "LAW2B_L" },
        { 34762, "LAW2B_M" },
        { 36141, "LAW2B_N" },
        { 37719, "LAW2B_O" },
        { 40549, "LAW2B_P" },
        { 42314, "LAW2B_Q" },
        { 44319, "LAW2B_R" },
        { 46344, "LAW2B_S" },
        { 50737, "LAW2B_T" },
        { 54654, "LAW2B_U" },
        { 60868, "LAW2B_V" },
        { 64355, "LAW2B_W" },
    },
    clearLinesAt = 66768,
}

--[[--------------------------------------------------------------------------
    The chef on Ocean Drive, and the fight in the alley
--------------------------------------------------------------------------]]

local CHEF = {
    -- $2143..$2145: his post. The SCM put them at these numbers when the block
    -- opened and reused them for the pickup's fallback position.
    post = { 433.7, -575.9, 9.7 },
    -- $2125: model 111 (special character slot 3, 'CHEF'), ped type 5.
    model = 111,
    pedType = 5,
    heading = 70.0,
    health = 100,

    meetRadius = { 8.0, 8.0, 3.0 },
    postRadius = { 8.0, 8.0, 3.0 },
    talkRadius = { 0.7, 0.7, 2.0 },

    -- The two cameras of the telephone beat, and where the player is warped out
    -- to if he is still in a car when they end (every two seconds).
    cam = { 434.913, -575.577, 11.245 },
    look = { 433.925, -575.73, 11.256 },
    cam2 = { 431.418, -566.374, 16.361 },
    look2 = { 431.554, -567.186, 15.795 },
    warp = { 428.4, -573.7, 9.7 },
    warpMs = 2000,

    -- The controller-mode help lines: 0 and 1 the keyboard, 2 the joypad, 3 the
    -- mouse.
    helpKeyboard = "HELP17",
    helpJoypad = "HELP18",
    helpMouse = "HELP55",

    -- The mission audio of the telephone beat: the first pair in slots 1 and 2,
    -- then the single line LAW2_3 in slot 1.
    audio = { { 1, "LAW2_1" }, { 2, "LAW2_2" } },
    audio2 = { 1, "LAW2_3" },

    -- The cleaver he drops: create_pickup 258 type 3.
    pickupModel = 258,
    pickupType = 3,
}

--[[--------------------------------------------------------------------------
    Lance, his car, and the three chefs behind him
--------------------------------------------------------------------------]]

local LANCE = {
    -- LAW_2C's set, and where the player is staged: the same alley, from the
    -- front.
    scene = { 440.163, -567.622, 10.031 },
    stage = { 433.0, -574.5, 9.6 },
    stageHeading = 327.0,
    clearRadius = 20.0,
    cutscene = "LAW_2C",

    chars = {
        { 1, "CSPLAY" },
        { 2, "CSBUDDY" },                 -- Lance
    },
    gun = { 295, "GUNCOLT" },
    cast = {
        { 109, "CSPLAY" },
        { 110, "CSBUDDY" },
        { 111, "CHEF01" },
        { 111, "CHEF02" },
        { 111, "CHEF03" },
        { 295, "GUNCOLT" },
    },

    -- LAW2C_A at 3050 through LAW2C_K at 39100, and the two closing waits.
    lines = {
        { 3050, "LAW2C_A" },
        { 9000, "LAW2C_B" },
        { 10080, "LAW2C_C" },
        { 13080, "LAW2C_D" },
        { 14250, "LAW2C_E" },
        { 21170, "LAW2C_F" },
        { 23160, "LAW2C_G" },
        { 28030, "LAW2C_H" },
        { 34070, "LAW2C_I" },
        { 36060, "LAW2C_J" },
        { 39100, "LAW2C_K" },
    },
    clearLinesAt = 40100,
    fadeOutAt = 40744,

    -- $Lance_Vance: model 112 (special character slot 4, 'IGBUDDY'), ped type 5,
    -- personality 16, facing 143, with the Colt Python and a lot of ammunition.
    at = { 433.1, -575.8, 9.6 },
    heading = 143.0,
    personality = 16,
    model = 112,
    weapon = 17,
    ammo = 9999,

    -- One clear_area 0 the SCM did before Lance existed, at 265.7 -929.3 9.7.
    clearAt = { 265.7, -929.3, 9.7 },
    clearAtRadius = 4.0,

    -- $26: his car, model 141, and the blip $2139 above it.
    carModel = 141,
    car = { 431.3, -655.4, 10.6 },
    carHeading = 156.0,
    carHealth = 2000,
    carClearRadius = 6.0,
    carColour = 1,

    -- The player's Colt Python: weapon 17, 34 rounds.
    playerWeapon = 17,
    playerAmmo = 34,

    -- $2126, $2127 and $2128: the three chefs behind Lance, model 111, ped type
    -- 5, personality 16, heading 154, with the weapon the SCM gave each of them
    -- and the clear_area 0 that goes with the spot.
    goons = {
        { x = 439.2, y = -567.9, z = 9.6, weapon = 8, clear = { 439.0, -567.7, 9.6 } },
        { x = 438.2, y = -567.8, z = 9.6, weapon = 5, clear = { 437.4, -567.8, 9.6 } },
        { x = 437.2, y = -567.4, z = 9.6, weapon = 8, clear = { 435.4, -566.2, 9.6 } },
    },
    goonModel = 111,
    goonType = 5,
    goonPersonality = 16,
    goonHeading = 154.0,
    goonClearRadius = 1.0,

    -- His own run down the alley, in the SCM's order: from 427.6 -584.7 through
    -- 421.0 -598.1, 413.3 -614.3 and 405.6 -632.4 to the car at 429.5 -653.7.
    runFrom = { 427.6, -584.7, 10.6 },
    runTo = {
        { 421.0, -598.1, 10.6 },
        { 413.3, -614.3, 10.6 },
        { 405.6, -632.4, 10.6 },
        { 429.1, -648.7, 10.6 },
        { 429.5, -653.7, 10.6 },
    },
    runRadius = { 1.0, 1.0, 5.0 },

    -- The gun hand-over's cameras and help lines.
    gunCam = { 430.001, -576.716, 11.667 },
    gunLook = { 430.808, -576.17, 11.442 },
    gunCam2 = { 430.575, -575.37, 11.484 },
    gunLook2 = { 430.389, -576.35, 11.405 },
    gunHelpKeyboard = "GUN_2A",
    gunHelpJoypad = "GUN_2C",
    gunHelpMouse = "GUN_2D",
}
LANCE.runSteps = #LANCE.runTo - 1

--[[--------------------------------------------------------------------------
    The drive with Lance: Ammu-Nation, and back to the hotel
--------------------------------------------------------------------------]]

local RIDE = {
    -- The ride's two voice lines (LANAMU1 and LANAMU2 in slots 1 and 2), and
    -- LAW2_5 in slot 2 at the hotel.
    audio = { { 1, "LANAMU1" }, { 2, "LANAMU2" } },
    hotelAudio = { slot = 2, key = "LAW2_5" },

    -- $531..$533: the blip at the Ammu-Nation door, sprite 16
    -- (create_marker 16).
    shopBlip = { -63.4, -1481.8, 9.4 },
    shopSprite = 16,

    -- The stop the shop's camera sequence happens at: -53.7 -1482.9 10.4,
    -- radius 3.0 4.0 3.0, stopped.
    shop = { -53.7, -1482.9, 10.4 },
    shopRadius = { 3.0, 4.0, 3.0 },

    -- The shop window's cameras and help lines, in the SCM's own order: the
    -- counter, then the shelf, the till, the racks and the two repeats that
    -- carry HELP46 and HELP47.
    shopCam = { -54.73, -1479.25, 11.418 },
    shopLook = { -55.647, -1479.631, 11.299 },
    shopCam2 = { -63.091, -1483.0601, 12.398 },
    shopLook2 = { -63.189, -1484.0551, 12.396 },
    shopCam3 = { -61.233, -1482.864, 11.818 },
    shopLook3 = { -61.601, -1483.793, 11.811 },
    shopCam4 = { -68.227, -1479.8929, 11.67 },
    shopLook4 = { -67.359, -1480.3719, 11.544 },

    -- The hotel checkpoint.
    hotelBlip = { 242.6, -1281.2, 10.0 },

    -- The box the car has to be in for the drive to be over. The SCM tests two
    -- of them: the loop's own, and the wider one that ends it.
    hotelArea = { 272.8, -1341.5, 16.0, 212.5, -1280.0, 8.0 },
    hotelArea2 = { 272.9, -1220.6, 16.0, 212.5, -1280.0, 8.0 },

    -- Where the car is put for the arrival, its two approaches, and where it
    -- drives off to at the end.
    arriveCarA = { x = 236.7, y = -1308.2, z = -100.0, heading = 347.3 },
    arriveCarB = { x = 246.3, y = -1257.7, z = -100.0, heading = 171.8 },
    arriveTarget = { 242.35, -1279.9, 10.9 },
    depart = { 200.2, -1460.3, 10.9 },

    -- The arrival, goodbye and departure cameras, chosen by whether the car came
    -- from the south ($2142).
    arriveCamA = { 239.295, -1283.295, 10.713 },
    arriveLookA = { 239.799, -1282.436, 10.622 },
    arriveCamB = { 237.96, -1286.392, 10.586 },
    arriveLookB = { 238.473, -1285.5341, 10.609 },
    goodbyeCamA = { 237.787, -1282.583, 12.615 },
    goodbyeLookA = { 238.638, -1282.366, 12.135 },
    goodbyeCamB = { 239.975, -1273.806, 12.873 },
    goodbyeLookB = { 240.511, -1274.468, 12.35 },
    departCamA = { 245.135, -1276.517, 11.71 },
    departLookA = { 244.775, -1277.4301, 11.519 },
    departCamB = { 242.804, -1271.559, 10.617 },
    departLookB = { 242.975, -1272.5439, 10.603 },

    -- The car's own drive away, and how long the SCM waited for it to arrive.
    departSpeed = 40.0,
    departStyle = 3,
    departRadius = { 4.0, 4.0, 4.0 },
    departTimeout = 4000,
}

--[[--------------------------------------------------------------------------
    The mission's own state

    The SCM's locals and globals: $2125 (the chef), $2126..$2128 (the three
    chefs behind Lance), $Lance_Vance, $26 (his car), $2124 (the bike the player
    arrived on), $1013 (the club's door), 10@ (the cleaver pickup), and the
    flags the ride carries from one loop to the next.
--------------------------------------------------------------------------]]

local state = {
    player = nil,
    cutscene = false,          -- a cutscene is up and has to be cleared
    door = nil,                -- $1013
    bike = nil,                -- $2124
    chef = nil,                -- $2125
    pickup = nil,              -- 10@
    lance = nil,               -- $Lance_Vance
    car = nil,                 -- $26
    goons = {},                -- $2126..$2128

    leftBehind = false,        -- $56, the "you left Lance behind" line played
    carBlipUp = false,         -- $2122, the car's blip is meant to be up
    chaseStarted = false,      -- 8@, the three chefs have been sent at the player
    chefReturning = false,     -- 12@, the chef is walking back to his post
}

-- The blips, by the SCM's own names for them: 15@ the club checkpoint, $19 the
-- chef, 11@ the pickup, 4@ the objective, $57 Lance and $2139 his car.
local blips = {}

--- Takes one blip off the map, whatever state it is in.
---@param name string
function blips.drop(name)
    if blips[name] ~= nil then
        cmd.REMOVE_BLIP(blips[name])
        blips[name] = nil
    end
end

--- Puts one up: the old handle goes first, so two can never sit in the same
--- place and the same handle is never added twice.
---@param name string
---@param handle integer|nil
function blips.put(name, handle)
    blips.drop(name)
    if handle ~= nil then
        blips[name] = handle
    end
end

--- remove_blip for every blip this mission owns (:LAWYER2_13398 and the death
--- path), safe to run when some of them were never created.
function blips.clearAll()
    blips.drop("club")
    blips.drop("chef")
    blips.drop("pickup")
    blips.drop("objective")
    blips.drop("lance")
    blips.drop("car")
end

--[[--------------------------------------------------------------------------
    Small helpers
--------------------------------------------------------------------------]]

--- Waits for the screen to stop fading: the SCM's
--- "if get_fading_status ... wait 0" loops.
---@param m missionContext
local function waitForFade(m)
    m:waitUntil(function() return not playback.fading() end)
end

--- The SCM's "TIMERB = 0 ... if TIMERB <= N ... if is_button_pressed 0 16"
--- window: waits up to `ms` and says whether the cross button ended it early.
---@param m missionContext
---@param ms integer
---@return boolean pressed
local function waitForCross(m, ms)
    local started = m:now()
    while m:now() - started <= ms do
        m:wait(0)
        if cmd.IS_BUTTON_PRESSED(0, 16) then
            return true
        end
    end
    return false
end

--- The SCM's "if or not has_model_loaded ... wait 0" loops.
---@param m missionContext
---@param models integer[]
local function waitForModels(m, models)
    m:waitUntil(function()
        for _, model in ipairs(models) do
            if not cmd.HAS_MODEL_LOADED(model) then
                return false
            end
        end
        return true
    end)
end

--- HAS_SPECIAL_CHARACTER_LOADED for every slot in the list.
---@param m missionContext
---@param chars table[] { slot, key }
local function waitForChars(m, chars)
    m:waitUntil(function()
        for _, char in ipairs(chars) do
            if not cmd.HAS_SPECIAL_CHARACTER_LOADED(char[1]) then
                return false
            end
        end
        return true
    end)
end

--- The SCM's "if not can_player_start_mission ... 5000 > $30" loop: it waits up
--- to five seconds for the player to be free to start a mission, so a cutscene
--- does not begin while he is still in a script's hands.
---@param m missionContext
local function waitForMissionSlot(m)
    local started = m:now()
    m:waitUntil(function()
        return cmd.CAN_PLAYER_START_MISSION(0) or m:now() - started > 5000
    end)
end

--- Builds a cutscene's objects from its cast: `name` is loaded, the offset and
--- the near clip set, then each object created with its animation. The third
--- field of a cast entry marks an animation the SCM set to loop, which
--- SET_CUTSCENE_ANIM_TO_LOOP has to be told before the object is given it.
---@param name string
---@param offset number[]
---@param nearClip number
---@param cast table[]
local function buildCutscene(name, offset, nearClip, cast)
    cutscene.load(name)                        -- load_cutscene
    cutscene.offset(offset[1], offset[2], offset[3])
    cutscene.nearClip(nearClip)                -- set_near_clip
    for _, member in ipairs(cast) do
        if member[3] then
            cutscene.loop(member[2])           -- set_cutscene_anim_to_loop
        end
        cutscene.object(member[1], member[2])  -- create_cutscene_object + anim
    end
    state.cutscene = true
end

--- Says every line at its mark: the SCM's
--- "if N > $cut_scene_time ... wait 0 ... print_now" loops, one after another.
---@param lines table[]
local function sayLines(lines)
    for _, line in ipairs(lines) do
        cutscene.untilTime(line[1])
        cutscene.say(line[2])
    end
end

--- MAIN.SCM's `if not is_char_dead`: the player ped and every character the
--- mission made are asked the same way.
---@param handle integer|nil
---@return boolean
local function dead(handle)
    return handle ~= nil and cmd.IS_CHAR_DEAD(handle)
end

--- The controller-mode help line the SCM picked between with
--- `get_controller_mode $18`: 0 and 1 the keyboard, 2 the joypad, 3 the mouse.
---@param keyboard string
---@param joypad string
---@param mouse string
local function printControllerHelp(keyboard, joypad, mouse)
    local mode = cmd.GET_CONTROLLER_MODE()
    if mode == 0 or mode == 1 then
        cmd.PRINT_HELP(keyboard)
    elseif mode == 2 then
        cmd.PRINT_HELP(joypad)
    elseif mode == 3 then
        cmd.PRINT_HELP(mouse)
    end
end

--- $1013: the club's back door. The SCM deletes the door object and makes the
--- other one every time it changes - `create_object_no_offset $1013 =
--- init_object #OD_CLBDR_OPEN/#OD_CLBDR_CLOSE at 490.34 -77.017 11.598`. The
--- object belongs to this mission here, because the 'SHIT' script that owns it
--- in main.scm is not ported, so the handle is kept and deleted on the way out.
---@param open boolean
local function setClubDoor(open)
    if state.door ~= nil then
        cmd.DELETE_OBJECT(state.door)          -- delete_object $1013
        state.door = nil
    end
    state.door = cmd.CREATE_OBJECT_NO_OFFSET(
        open and CLUB.doorOpen or CLUB.doorClosed,
        CLUB.door[1], CLUB.door[2], CLUB.door[3])
end

--[[--------------------------------------------------------------------------
    Failure

    The SCM fails the mission for one thing only, twice over: Lance dying, and
    his car being wrecked. It prints 'COK2_26' first when it is Lance
    (:LAWYER2_7612, _8407, _9299, _9434, _10285, _11283, _11412, _13150). The
    player being wasted or busted is the framework's own check, made after every
    wait (core/mission.lua).
--------------------------------------------------------------------------]]

---@return string|nil
local function failReason()
    if state.lance ~= nil and dead(state.lance) then
        cmd.PRINT_NOW("COK2_26", 5000, 2)
        return "Lance is dead"
    end
    if state.car ~= nil and cmd.IS_CAR_DEAD(state.car) then
        return "Lance's car is wrecked"
    end
    return nil
end

--[[--------------------------------------------------------------------------
    Ken's office
--------------------------------------------------------------------------]]

--- The block's opening (:LAWYER2_36 to :LAWYER2_437): the text, the cast and
--- the set.
---@param m missionContext
local function prepareOffice(m)
    cmd.SCRIPT_NAME("LAWYER2")                    -- script_name 'LAWYER2'
    m:wait(0)                                     -- wait 0
    cmd.LOAD_MISSION_TEXT("LAWYER2")              -- load_mission_text 'LAWYER2'
    cmd.SET_SHORTCUT_DROPOFF_POINT_FOR_MISSION(110.6, -824.2, 9.6, 327.9)
    cmd.CLEAR_HELP()                              -- clear_help
    -- The SCM then zeroes 14@, $2132..$2138, $2120, $38, $39, $33, $34, 5@,
    -- $2121, $56, 6@, $2122, $2140, $2141, 8@, 12@, 7@, 13@, $2123 and $2142,
    -- and puts $2143..$2145 at the chef's post. They are locals here and the
    -- post is a constant; a second run through `start()` gets fresh ones.

    cmd.SET_AREA_VISIBLE(OFFICE.areaVisible)      -- set_area_visible 6
    for _, char in ipairs(OFFICE.chars) do
        cmd.LOAD_SPECIAL_CHARACTER(char[1], char[2])
    end
    for _, model in ipairs(OFFICE.models) do
        cmd.LOAD_SPECIAL_MODEL(model[1], model[2])
    end
    cmd.LOAD_ALL_MODELS_NOW()                     -- load_all_models_now

    -- :LAWYER2_387 waited for the two characters and the four models in one
    -- "if or" loop; one wait for all of them is the same.
    waitForChars(m, OFFICE.chars)
    waitForModels(m, { 295, 296, 297, 298 })

    cmd.LOAD_SCENE(OFFICE.scene[1], OFFICE.scene[2], OFFICE.scene[3])
end

--- The LAW_2A cutscene (:LAWYER2_437 to :LAWYER2_1355).
---@param m missionContext
local function playOfficeScene(m)
    buildCutscene(OFFICE.cutscene, OFFICE.offset, 0.1, OFFICE.cast)

    -- clear_area 1 / set_player_coordinates / set_player_heading: the player is
    -- taken to the office door, which is where the cutscene is staged.
    cmd.CLEAR_AREA(OFFICE.door[1], OFFICE.door[2], OFFICE.door[3],
        OFFICE.clearRadius, 1)
    cmd.SET_PLAYER_COORDINATES(0, OFFICE.door[1], OFFICE.door[2], OFFICE.door[3])
    cmd.SET_PLAYER_HEADING(0, OFFICE.doorHeading)

    playback.fade(1500, 1)                        -- do_fade 1 1500
    cmd.SWITCH_RUBBISH(0)                         -- switch_rubbish 0
    cmd.SWITCH_STREAMING(1)                       -- switch_streaming 1
    cutscene.start()                              -- start_cutscene

    sayLines(OFFICE.lines)
    cutscene.untilTime(OFFICE.clearLinesAt)
    cutscene.clearPrints()                        -- clear_prints
    cutscene.untilTime(OFFICE.fadeOutAt)
    playback.fade(1500, 0)                        -- do_fade 0 1500
    cutscene.clearPrints()                        -- clear_prints
    waitForFade(m)

    cmd.SWITCH_RUBBISH(1)                         -- switch_rubbish 1
    cutscene.clear()                              -- clear_cutscene
    state.cutscene = false
    cmd.SET_CAMERA_IN_FRONT_OF_PLAYER()           -- set_camera_in_front_of_player
    for _, char in ipairs(OFFICE.chars) do
        cmd.UNLOAD_SPECIAL_CHARACTER(char[1])
    end
    for _, model in ipairs(OFFICE.models) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model[1])
    end
    cmd.SET_AREA_VISIBLE(0)                       -- set_area_visible 0
    cmd.LOAD_SCENE(OFFICE.street[1], OFFICE.street[2], OFFICE.street[3])
    -- $993 = 1: the 'SHIT' flag that says the club's back door is open. The
    -- flags belong to a script this story does not have; the door is opened by
    -- openTheAlley below instead.
end

--- The street again (:LAWYER2_1355 to :LAWYER2_1506): the club's back door
--- opened for the arrival, the objective and the checkpoint.
---@param m missionContext
local function openTheAlley(m)
    setClubDoor(true)                             -- init_object #OD_CLBDR_OPEN
    m:wait(500)                                   -- wait 500
    playback.fade(1500, 1)                        -- do_fade 1 1500
    cmd.PRINT_NOW("LAW2_6", 10000, 2)             -- print_now 'LAW2_6' time 10000 2

    -- add_blip_for_coord 15@ = create_checkpoint_at $513 $514 $515
    blips.put("club", cmd.ADD_BLIP_FOR_COORD(
        CLUB.blip[1], CLUB.blip[2], CLUB.blip[3]))
end

--[[--------------------------------------------------------------------------
    The Malibu Club's back alley
--------------------------------------------------------------------------]]

--- The ride to the club (:LAWYER2_1506): the SCM leaves the loop as soon as the
--- player is at the club on foot, or there on a bike - the bike is kept so it
--- can be parked out of the way.
---@param m missionContext
local function toTheClub(m)
    while true do
        if cmd.LOCATE_PLAYER_ON_FOOT_3D(0, CLUB.check[1], CLUB.check[2],
            CLUB.check[3], CLUB.radius[1], CLUB.radius[2], CLUB.radius[3], 0) then
            return
        end
        m:wait(0)
        if cmd.LOCATE_PLAYER_ANY_MEANS_3D(0, CLUB.check[1], CLUB.check[2],
            CLUB.check[3], CLUB.radius[1], CLUB.radius[2], CLUB.radius[3], 0)
            and cmd.IS_PLAYER_ON_ANY_BIKE(0) then
            state.bike = cmd.STORE_CAR_PLAYER_IS_IN(0)      -- $2124
            return
        end
    end
end

--- The arrival at the club (:LAWYER2_1644 to :LAWYER2_2027): the bike parked,
--- the player put on foot at the door and walked into the alley while the door
--- is closed behind him.
---@param m missionContext
local function arriveAtTheClub(m)
    cmd.SET_PLAYER_CONTROL(0, 0)                  -- set_player_control ... False
    cmd.SWITCH_WIDESCREEN(1)                      -- switch_widescreen 1
    cmd.SET_FIXED_CAMERA_POSITION(CLUB.cam[1], CLUB.cam[2], CLUB.cam[3],
        0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(CLUB.look[1], CLUB.look[2], CLUB.look[3], 2)

    if cmd.IS_PLAYER_ON_ANY_BIKE(0) then
        if state.bike ~= nil and not cmd.IS_CAR_DEAD(state.bike) then
            cmd.SET_CAR_COORDINATES(state.bike,
                CLUB.bikePark[1], CLUB.bikePark[2], CLUB.bikePark[3])
            cmd.SET_CAR_HEADING(state.bike, CLUB.bikeHeading)
        end
        cmd.WARP_PLAYER_FROM_CAR_TO_COORD(0,
            CLUB.stand[1], CLUB.stand[2], CLUB.stand[3])
    else
        cmd.SET_PLAYER_COORDINATES(0,
            CLUB.stand[1], CLUB.stand[2], CLUB.stand[3])
    end
    cmd.SET_PLAYER_HEADING(0, CLUB.standHeading)
    cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(state.player, CLUB.walk[1], CLUB.walk[2])
    m:wait(1000)                                  -- wait 1000

    cmd.SET_FADING_COLOUR(0, 0, 0)                -- set_fading_colour 0 0 0
    playback.fade(1500, 0)                        -- do_fade 0 1500
    waitForFade(m)

    cmd.SET_CHAR_OBJ_NO_OBJ(state.player)         -- set_char_obj_no_obj
    setClubDoor(false)                            -- init_object #OD_CLBDR_CLOSE
    -- $993 = 0 and $986 = 0: two more 'SHIT' flags, and nothing here reads them.

    cmd.REQUEST_MODEL(LANCE.carModel)             -- request_model 141
    cmd.REQUEST_MODEL(274)                        -- request_model 274
    waitForMissionSlot(m)
end

--- The LAW_2B cutscene (:LAWYER2_2027 to :LAWYER2_3743), and the chef it ends
--- with: the set put away, the chef created at his post with his blip, and
--- LAW2_7 sending the player to him.
---@param m missionContext
local function playClubScene(m)
    cmd.MAKE_PLAYER_SAFE_FOR_CUTSCENE(0)          -- make_player_safe_for_cutscene
    cmd.SWITCH_RUBBISH(0)                         -- switch_rubbish 0
    cmd.SWITCH_STREAMING(0)                       -- switch_streaming 0
    for _, char in ipairs(CLUB.chars) do
        cmd.LOAD_SPECIAL_CHARACTER(char[1], char[2])
    end
    cmd.SET_AREA_VISIBLE(CLUB.areaVisible)        -- set_area_visible 17
    cmd.SET_EXTRA_COLOURS(1, 0)                   -- set_extra_colours 1 fade 0
    cmd.LOAD_ALL_MODELS_NOW()
    waitForChars(m, CLUB.chars)

    cmd.LOAD_SCENE(CLUB.scene[1], CLUB.scene[2], CLUB.scene[3])
    cmd.CLEAR_AREA(CLUB.scene[1], CLUB.scene[2], CLUB.scene[3],
        CLUB.sceneRadius, 1)
    buildCutscene(CLUB.cutscene, CLUB.scene, 0.3, CLUB.cast)

    cmd.CLEAR_AREA(CLUB.stage[1], CLUB.stage[2], CLUB.stage[3],
        CLUB.clearRadius, 1)
    cmd.SET_PLAYER_COORDINATES(0, CLUB.stage[1], CLUB.stage[2], CLUB.stage[3])
    cmd.SET_PLAYER_HEADING(0, CLUB.stageHeading)

    playback.fade(1500, 1)                        -- do_fade 1 1500
    cmd.SWITCH_STREAMING(1)                       -- switch_streaming 1
    cutscene.start()                              -- start_cutscene

    sayLines(CLUB.lines)
    cutscene.untilTime(CLUB.clearLinesAt)
    cutscene.clearPrints()                        -- clear_prints
    playback.fade(1500, 0)                        -- do_fade 0 1500
    cutscene.clearPrints()                        -- clear_prints
    waitForFade(m)
    cmd.PRINT_BIG(CLUB.card, 5000, 2)             -- print_big 'BEACH3' 5000 ms 2

    cmd.SWITCH_RUBBISH(1)                         -- switch_rubbish 1
    cutscene.clear()                              -- clear_cutscene
    state.cutscene = false
    cmd.SET_CAMERA_BEHIND_PLAYER()                -- set_camera_behind_player
    for _, char in ipairs(CLUB.chars) do
        cmd.UNLOAD_SPECIAL_CHARACTER(char[1])
    end
    cmd.CLEAR_EXTRA_COLOURS(0)                    -- clear_extra_colours 0
    cmd.SET_AREA_VISIBLE(0)                       -- set_area_visible 0
    cmd.LOAD_SCENE(CLUB.stage[1], CLUB.stage[2], CLUB.stage[3])

    -- The chef and Lance: model 111's character is CHEF in slot 3, and Lance is
    -- IGBUDDY in slot 4. The cleaver the chef drops is model 258.
    cmd.LOAD_SPECIAL_CHARACTER(3, "CHEF")
    cmd.LOAD_SPECIAL_CHARACTER(4, "IGBUDDY")
    cmd.REQUEST_MODEL(CHEF.pickupModel)           -- request_model 258
    cmd.LOAD_ALL_MODELS_NOW()
    -- :LAWYER2_3711 waits for models 141 and 274, which the arrival asked for.
    waitForModels(m, { LANCE.carModel, 274 })
    m:wait(500)                                   -- wait 500
    playback.fade(1500, 1)                        -- do_fade 1 1500

    blips.drop("club")                            -- remove_blip 15@

    -- create_char $2125 = create_actor_pedtype 5 model 111 at $2143 $2144 $2145
    state.chef = cmd.CREATE_CHAR(CHEF.pedType, CHEF.model,
        CHEF.post[1], CHEF.post[2], CHEF.post[3])
    cmd.SET_CHAR_HEADING(state.chef, CHEF.heading)          -- z_angle_to 70.0
    cmd.SET_CHAR_HEALTH(state.chef, CHEF.health)            -- health_to 100
    cmd.SET_CHAR_ANSWERING_MOBILE(state.chef, 1)            -- hold_cellphone 1
    cmd.CLEAR_CHAR_THREAT_SEARCH(state.chef)
    cmd.PRINT_NOW("LAW2_7", 10000, 2)             -- print_now 'LAW2_7' time 10000 2

    -- add_blip_for_char $19 = create_marker_above_actor $2125
    blips.put("chef", cmd.ADD_BLIP_FOR_CHAR(state.chef))
end

--[[--------------------------------------------------------------------------
    The chef on Ocean Drive
--------------------------------------------------------------------------]]

--- He goes back to his post when the player leaves him alone: the tail of
--- :LAWYER2_5043, used by the fight half of the loop below.
local function chefGoesBack()
    if dead(state.chef) then
        return
    end
    if not cmd.LOCATE_CHAR_ON_FOOT_3D(state.chef,
        CHEF.post[1], CHEF.post[2], CHEF.post[3],
        CHEF.postRadius[1], CHEF.postRadius[2], CHEF.postRadius[3], 0) then
        -- He has been pulled off his post: walk him back to it, once.
        if not state.chefReturning then
            cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(state.chef, CHEF.post[1], CHEF.post[2])
            state.chefReturning = true             -- 12@ = 1
        end
    elseif state.chefReturning and cmd.IS_CHAR_OBJECTIVE_PASSED(state.chef) then
        cmd.SET_CHAR_ANSWERING_MOBILE(state.chef, 1)
        state.chefReturning = false                -- 12@ = 0
    end
    -- :LAWYER2_5202: back on the phone as soon as the player leaves again.
    if cmd.LOCATE_PLAYER_ANY_MEANS_3D(0, CHEF.post[1], CHEF.post[2], CHEF.post[3],
        CHEF.postRadius[1], CHEF.postRadius[2], CHEF.postRadius[3], 0) then
        cmd.SET_CHAR_ANSWERING_MOBILE(state.chef, 0)
        cmd.SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT(state.chef, 0)
        state.chefReturning = false                -- 12@ = 0
    end
end

--- The chef's loop (:LAWYER2_3837 to :LAWYER2_5279): he is on the phone until
--- he is hit or the player walks up to him, then the camera beat, then the
--- fight and the phone call the player overhears.
---@param m missionContext
local function meetTheChef(m)
    local fightStarted = false            -- $2140
    local metTheChef = false              -- $2141
    local saidFirstPair = false           -- $38
    local saidSecondPair = false          -- $39
    local audioLoaded = false             -- $33
    local audioReady = false              -- $34
    local cameraDone = false              -- 13@
    local timerB = m:now()                -- TIMERB

    while not dead(state.chef) do
        m:wait(0)

        if not fightStarted then
            -- :LAWYER2_3837: hurt, so he hangs up and fights.
            if not cmd.IS_CHAR_HEALTH_GREATER(state.chef, 99) then
                cmd.SET_CHAR_ANSWERING_MOBILE(state.chef, 0)
                cmd.SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT(state.chef, 0)
                fightStarted = true                    -- $2140 = 1
            end

            -- :LAWYER2_3931: close enough for the camera beat.
            if not metTheChef and cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_3D(0,
                state.chef, CHEF.meetRadius[1], CHEF.meetRadius[2],
                CHEF.meetRadius[3], 0) then
                cmd.SET_PLAYER_CONTROL(0, 0)
                cmd.SWITCH_WIDESCREEN(1)
                if cmd.IS_PLAYER_IN_ANY_CAR(0) then
                    cmd.SET_CHAR_OBJ_LEAVE_ANY_CAR(state.player)
                end
                cmd.SET_FIXED_CAMERA_POSITION(CHEF.cam[1], CHEF.cam[2],
                    CHEF.cam[3], 0.0, 0.0, 0.0)
                cmd.POINT_CAMERA_AT_POINT(CHEF.look[1], CHEF.look[2],
                    CHEF.look[3], 2)
                m:wait(2000)                           -- wait 2000
                if not dead(state.chef) then
                    cmd.SET_FIXED_CAMERA_POSITION(CHEF.cam2[1], CHEF.cam2[2],
                        CHEF.cam2[3], 0.0, 0.0, 0.0)
                    cmd.POINT_CAMERA_AT_POINT(CHEF.look2[1], CHEF.look2[2],
                        CHEF.look2[3], 2)
                    cmd.CHAR_LOOK_AT_CHAR_ALWAYS(state.chef, state.player)
                    cmd.CHAR_LOOK_AT_CHAR_ALWAYS(state.player, state.chef)
                    cmd.TURN_CHAR_TO_FACE_CHAR(state.chef, state.player)
                    cmd.TURN_CHAR_TO_FACE_CHAR(state.player, state.chef)
                end
                timerB = m:now()                       -- TIMERB = 0

                -- :LAWYER2_4195: a player still in his car is taken out of it
                -- every two seconds until the objective can be given.
                while cmd.IS_PLAYER_IN_ANY_CAR(0) do
                    m:wait(0)
                    if m:now() - timerB > CHEF.warpMs then
                        cmd.WARP_PLAYER_FROM_CAR_TO_COORD(0,
                            CHEF.warp[1], CHEF.warp[2], CHEF.warp[3])
                    end
                end
                cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(state.player,
                    CHEF.post[1], CHEF.post[2])
                metTheChef = true                      -- $2141 = 1
            end

            -- :LAWYER2_4279: the phone call, once the camera beat is over.
            if metTheChef and not dead(state.chef) then
                if not saidFirstPair and m:now() - timerB > 0 then
                    if not audioLoaded then
                        for _, line in ipairs(CHEF.audio) do
                            cmd.LOAD_MISSION_AUDIO(line[1], line[2])
                        end
                        audioLoaded = true             -- $33 = 1
                    elseif cmd.HAS_MISSION_AUDIO_LOADED(1)
                        and cmd.HAS_MISSION_AUDIO_LOADED(2) then
                        audioReady = true              -- $34 = 1
                    end
                    if audioReady then
                        cmd.SHUT_PLAYER_UP(0, 1)
                        cmd.PLAY_MISSION_AUDIO(1)
                        if not dead(state.chef) then
                            cmd.SET_CHAR_ANSWERING_MOBILE(state.chef, 0)
                        end
                        cmd.PRINT_NOW("LAW2_1", 2000, 2)
                        cmd.SET_CHAR_WAIT_STATE(state.chef, 19, 10000)
                        if cmd.HAS_MISSION_AUDIO_FINISHED(1) then
                            cmd.SET_CHAR_WAIT_STATE(state.chef, 0, 100)
                            m:wait(500)                -- wait 500
                            cmd.PLAY_MISSION_AUDIO(2)
                            cmd.PRINT_NOW("LAW2_2", 2000, 2)
                            saidFirstPair = true       -- $38 = 1
                            audioLoaded, audioReady = false, false
                            timerB = m:now()
                        end
                    end
                end

                -- :LAWYER2_4578: no walk objective while he is in the chef's
                -- face.
                if not dead(state.chef) and cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_3D(0,
                    state.chef, CHEF.talkRadius[1], CHEF.talkRadius[2],
                    CHEF.talkRadius[3], 0) then
                    cmd.SET_CHAR_OBJ_NO_OBJ(state.player)
                end

                -- :LAWYER2_4635: the second line, two seconds later.
                if saidFirstPair and not saidSecondPair
                    and m:now() - timerB > 2000 then
                    if not audioLoaded then
                        cmd.LOAD_MISSION_AUDIO(CHEF.audio2[1], CHEF.audio2[2])
                        audioLoaded = true
                    elseif cmd.HAS_MISSION_AUDIO_LOADED(1) then
                        audioReady = true
                    end
                    if audioReady then
                        cmd.PLAY_MISSION_AUDIO(1)
                        cmd.PRINT_NOW("LAW2_3", 2000, 2)
                        cmd.SET_PLAYER_MOOD(0, 2, 60000)   -- mood 2, 60000 ms
                        cmd.SET_CHAR_WAIT_STATE(state.chef, 19, 1500)
                        if cmd.HAS_MISSION_AUDIO_FINISHED(1) then
                            cmd.SHUT_PLAYER_UP(0, 0)
                            saidSecondPair = true      -- $39 = 1
                            audioLoaded, audioReady = false, false
                            timerB = m:now()
                            fightStarted = true        -- $2140 = 1
                        end
                    end
                end
            end
        else
            -- :LAWYER2_4864: the camera comes down and the fight is the player's.
            if not cameraDone then
                if not dead(state.chef) then
                    cmd.STOP_CHAR_LOOKING(state.chef)
                    cmd.SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT(state.chef, 0)
                    cmd.SET_CHAR_OBJ_NO_OBJ(state.player)
                    cmd.SET_CHAR_WAIT_STATE(state.chef, 0, 0)
                    printControllerHelp(CHEF.helpKeyboard, CHEF.helpJoypad,
                        CHEF.helpMouse)
                end
                cmd.SET_PLAYER_CONTROL(0, 1)
                cmd.SWITCH_WIDESCREEN(0)
                playback.restoreJumpcut()              -- restore_camera_jumpcut
                cmd.SET_CAMERA_BEHIND_PLAYER()
                cameraDone = true                      -- 13@ = 1
            end

            chefGoesBack()                             -- :LAWYER2_5043
        end
    end
end

--- The cleaver, and the phone (:LAWYER2_5279 to :LAWYER2_5595).
---@param m missionContext
local function takeThePhone(m)
    cmd.SET_PLAYER_CONTROL(0, 1)                  -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                      -- switch_widescreen 0
    playback.restoreJumpcut()                     -- restore_camera_jumpcut
    cmd.SET_CAMERA_BEHIND_PLAYER()                -- set_camera_behind_player
    cmd.STOP_PLAYER_LOOKING(0)                    -- stop_char_looking $player_actor
    blips.drop("chef")                            -- remove_blip $19

    -- create_pickup 10@ = create_pickup 258 type 3 at the corpse: his own
    -- drop-off point, half a metre up, or his post if there is no corpse.
    if cmd.DOES_CHAR_EXIST(state.chef) then
        local x, y, z = cmd.GET_DEAD_CHAR_PICKUP_COORDS(state.chef)
        state.pickup = cmd.CREATE_PICKUP(CHEF.pickupModel, CHEF.pickupType,
            x, y, z + 0.5)
    else
        state.pickup = cmd.CREATE_PICKUP(CHEF.pickupModel, CHEF.pickupType,
            CHEF.post[1], CHEF.post[2], CHEF.post[3])
    end
    -- add_blip_for_pickup 11@ = create_marker_above_pickup 10@
    blips.put("pickup", cmd.ADD_BLIP_FOR_PICKUP(state.pickup))
    cmd.PRINT_NOW("LAW2_11", 5000, 2)

    m:waitUntil(function()
        return cmd.HAS_PICKUP_BEEN_COLLECTED(state.pickup)
    end)

    cmd.SET_PLAYER_CONTROL(0, 0)
    cmd.CLEAR_THIS_PRINT("LAW2_11")               -- clear_this_print 'LAW2_11'
    cmd.PRINT_HELP("LAW2_12")                     -- print_help 'LAW2_12'
    blips.drop("pickup")                          -- remove_blip 11@
    m:wait(1500)                                  -- wait 1500
    cmd.SET_FADING_COLOUR(0, 0, 0)
    playback.fade(1000, 0)                        -- do_fade 0 1000
    waitForFade(m)
    cmd.CLEAR_HELP()                              -- clear_help
    cmd.DELETE_CHAR(state.chef)                   -- delete_char $2125
    state.chef = nil
    blips.drop("chef")                            -- remove_blip $19
    waitForMissionSlot(m)
end

--[[--------------------------------------------------------------------------
    Lance
--------------------------------------------------------------------------]]

--- The LAW_2C cutscene (:LAWYER2_5595 to :LAWYER2_6757).
---@param m missionContext
local function playLanceScene(m)
    cmd.MAKE_PLAYER_SAFE_FOR_CUTSCENE(0)
    cmd.SWITCH_RUBBISH(0)
    cmd.SWITCH_STREAMING(0)
    for _, char in ipairs(LANCE.chars) do
        cmd.LOAD_SPECIAL_CHARACTER(char[1], char[2])
    end
    cmd.LOAD_SPECIAL_MODEL(LANCE.gun[1], LANCE.gun[2])
    cmd.LOAD_SCENE(LANCE.scene[1], LANCE.scene[2], LANCE.scene[3])
    cmd.LOAD_ALL_MODELS_NOW()

    -- :LAWYER2_5664 waits for the characters, model 295 and slot 3 as well;
    -- slot 3 still holds CHEF from the club, so the rest is the same wait.
    waitForChars(m, LANCE.chars)
    waitForModels(m, { LANCE.gun[1] })

    cmd.CLEAR_AREA(CHEF.post[1], CHEF.post[2], CHEF.post[3],
        LANCE.clearRadius, 1)
    buildCutscene(LANCE.cutscene, LANCE.scene, 0.1, LANCE.cast)

    if cmd.IS_PLAYER_IN_ANY_CAR(0) then
        cmd.WARP_PLAYER_FROM_CAR_TO_COORD(0,
            LANCE.stage[1], LANCE.stage[2], LANCE.stage[3])
    else
        cmd.SET_PLAYER_COORDINATES(0,
            LANCE.stage[1], LANCE.stage[2], LANCE.stage[3])
    end

    playback.fade(1500, 1)                        -- do_fade 1 1500
    cmd.SWITCH_RUBBISH(0)                         -- switch_rubbish 0
    cmd.SWITCH_STREAMING(1)                       -- switch_streaming 1
    cutscene.start()                              -- start_cutscene

    sayLines(LANCE.lines)
    cutscene.untilTime(LANCE.clearLinesAt)
    cutscene.clearPrints()                        -- clear_prints
    cutscene.untilTime(LANCE.fadeOutAt)
    playback.fade(1500, 0)                        -- do_fade 0 1500
    cutscene.clearPrints()                        -- clear_prints
    waitForFade(m)

    cmd.SWITCH_RUBBISH(1)                         -- switch_rubbish 1
    cutscene.clear()                              -- clear_cutscene
    state.cutscene = false
    for _, char in ipairs(LANCE.chars) do
        cmd.UNLOAD_SPECIAL_CHARACTER(char[1])
    end
    cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(LANCE.gun[1])
    cmd.SET_PLAYER_CONTROL(0, 0)                  -- set_player_control ... False

    cmd.REQUEST_MODEL(266)                        -- request_model 266
    cmd.REQUEST_MODEL(263)                        -- request_model 263
    waitForModels(m, { 266, 263 })

    if cmd.IS_PLAYER_IN_ANY_CAR(0) then
        cmd.WARP_PLAYER_FROM_CAR_TO_COORD(0,
            LANCE.stage[1], LANCE.stage[2], LANCE.stage[3])
    else
        cmd.SET_PLAYER_COORDINATES(0,
            LANCE.stage[1], LANCE.stage[2], LANCE.stage[3])
    end
    cmd.SET_PLAYER_HEADING(0, LANCE.stageHeading)
end

--- Lance, his car and the three chefs (:LAWYER2_6757 to :LAWYER2_7612).
---@param m missionContext
local function giveTheGun(m)
    cmd.CLEAR_AREA(LANCE.clearAt[1], LANCE.clearAt[2], LANCE.clearAt[3],
        LANCE.clearAtRadius, 0)

    -- create_char $Lance_Vance = create_actor_pedtype 5 model 112 ...
    state.lance = cmd.CREATE_CHAR(5, LANCE.model,
        LANCE.at[1], LANCE.at[2], LANCE.at[3])
    cmd.SET_CHAR_HEADING(state.lance, LANCE.heading)
    cmd.SET_CHAR_PERSONALITY(state.lance, LANCE.personality)
    cmd.SET_CHAR_AS_PLAYER_FRIEND(state.lance, 0, 1)
    cmd.SET_CHAR_NEVER_TARGETTED(state.lance, 1)
    cmd.SET_CHAR_SUFFERS_CRITICAL_HITS(state.lance, 0)
    cmd.GIVE_WEAPON_TO_CHAR(state.lance, LANCE.weapon, LANCE.ammo)
    -- add_blip_for_char $57 = create_marker_above_actor $Lance_Vance
    blips.put("lance", cmd.ADD_BLIP_FOR_CHAR(state.lance))

    -- $26: his car, parked down the alley.
    cmd.CLEAR_AREA(LANCE.car[1], LANCE.car[2], 9.7, LANCE.carClearRadius, 0)
    state.car = cmd.CREATE_CAR(LANCE.carModel,
        LANCE.car[1], LANCE.car[2], LANCE.car[3])
    cmd.SET_CAR_HEALTH(state.car, LANCE.carHealth)
    cmd.LOCK_CAR_DOORS(state.car, 1)
    cmd.SET_CAR_HEADING(state.car, LANCE.carHeading)
    cmd.CHANGE_CAR_COLOUR(state.car, LANCE.carColour, LANCE.carColour)
    -- add_blip_for_car $2139 = create_marker_above_car $26
    blips.put("car", cmd.ADD_BLIP_FOR_CAR(state.car))

    cmd.SET_CHAR_CANT_BE_DRAGGED_OUT(state.lance, 1)
    cmd.SET_CHAR_STAY_IN_CAR_WHEN_JACKED(state.lance, 1)

    -- give_weapon_to_player $player_char weapon 17 ammo 34, into his hands.
    cmd.GIVE_WEAPON_TO_PLAYER(0, LANCE.playerWeapon, LANCE.playerAmmo)
    cmd.SET_CURRENT_PLAYER_WEAPON(0, LANCE.playerWeapon)

    -- $2126..$2128: the three chefs waiting behind Lance.
    state.goons = {}
    for index, goon in ipairs(LANCE.goons) do
        cmd.CLEAR_AREA(goon.clear[1], goon.clear[2], goon.clear[3],
            LANCE.goonClearRadius, 0)
        local ped = cmd.CREATE_CHAR(LANCE.goonType, LANCE.goonModel,
            goon.x, goon.y, goon.z)
        cmd.CLEAR_CHAR_THREAT_SEARCH(ped)
        cmd.SET_CHAR_PERSONALITY(ped, LANCE.goonPersonality)
        cmd.GIVE_WEAPON_TO_CHAR(ped, goon.weapon, 0)
        cmd.SET_CHAR_HEADING(ped, LANCE.goonHeading)
        state.goons[index] = ped
    end

    -- :LAWYER2_7273: the hand-over, shot the way the SCM shot it.
    cmd.LOAD_MISSION_AUDIO(1, "LAW2_4")
    cmd.SWITCH_WIDESCREEN(1)
    m:wait(0)                                     -- wait 0
    if not dead(state.goons[2]) then
        cmd.SET_CHAR_OBJ_AIM_GUN_AT_CHAR(state.player, state.goons[2])
    end
    m:wait(500)                                   -- wait 500
    playback.fade(1500, 1)                        -- do_fade 1 1500
    cmd.SET_FIXED_CAMERA_POSITION(LANCE.gunCam[1], LANCE.gunCam[2],
        LANCE.gunCam[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(LANCE.gunLook[1], LANCE.gunLook[2],
        LANCE.gunLook[3], 2)
    m:wait(1000)                                  -- wait 1000
    if not dead(state.lance) then
        cmd.SET_CHAR_OBJ_RUN_TO_COORD(state.lance,
            LANCE.runTo[1][1], LANCE.runTo[1][2])
    end
    m:wait(1000)                                  -- wait 1000
    cmd.SET_FIXED_CAMERA_POSITION(LANCE.gunCam2[1], LANCE.gunCam2[2],
        LANCE.gunCam2[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(LANCE.gunLook2[1], LANCE.gunLook2[2],
        LANCE.gunLook2[3], 2)
    if cmd.HAS_MISSION_AUDIO_LOADED(1) then
        cmd.PLAY_MISSION_AUDIO(1)                 -- play_mission_audio 1
    end
    cmd.PRINT_NOW("LAW2_4", 2000, 2)              -- print_now 'LAW2_4' time 2000 2
    m:wait(500)                                   -- wait 500
    printControllerHelp(LANCE.gunHelpKeyboard, LANCE.gunHelpJoypad,
        LANCE.gunHelpMouse)

    cmd.SET_CHAR_OBJ_NO_OBJ(state.player)
    cmd.SET_PLAYER_CONTROL(0, 1)                  -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                      -- switch_widescreen 0
    playback.restoreJumpcut()                     -- restore_camera_jumpcut
end

--[[--------------------------------------------------------------------------
    The drive with Lance
--------------------------------------------------------------------------]]

--- The three chefs' chase, the part the SCM did every second: the threat search
--- the first time, then the follow path to where the player is. 8@ is
--- `state.chaseStarted`, which the SCM set once and never cleared.
---@param m missionContext
---@param timerB integer
---@return integer timerB
local function runTheGoons(m, timerB)
    if m:now() - timerB <= 1000 then
        return timerB
    end
    if not state.chaseStarted then
        for index = 1, #LANCE.goons do
            local goon = state.goons[index]
            if goon ~= nil and not dead(goon) then
                cmd.SET_CHAR_THREAT_SEARCH(goon, 1)
                cmd.SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT(goon, 0)
            end
        end
        state.chaseStarted = true                 -- 8@ = 1
    end
    local px, py, pz = cmd.GET_PLAYER_COORDINATES(0)   -- $95 $96 $97
    for index = 1, #LANCE.goons do
        local goon = state.goons[index]
        if goon ~= nil and not dead(goon)
            and not cmd.IS_CHAR_WANDER_PATH_CLEAR(goon, px, py, pz, 4.0) then
            cmd.CHAR_FOLLOW_PATH(goon, px, py, pz, 2.0, 1)
        end
    end
    return m:now()
end

--- The two blips the ride keeps in step: Lance's while he is left behind, and
--- the car's while Lance is not in it (:LAWYER2_9002 to :LAWYER2_9098, written
--- once here and used by the three loops that follow).
---@param blipRadius number
local function keepRideBlips(blipRadius)
    if state.car == nil or state.lance == nil then
        return
    end
    if not cmd.IS_CAR_DEAD(state.car) and cmd.IS_PLAYER_IN_CAR(0, state.car) then
        if not cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_3D(0, state.lance,
            blipRadius, blipRadius, 10.0, 0) then
            if not state.leftBehind then
                blips.put("lance", cmd.ADD_BLIP_FOR_CHAR(state.lance))
                cmd.PRINT_NOW("LAW2_13", 5000, 2)
                state.leftBehind = true           -- $56 = 1
            end
        else
            if not cmd.IS_CAR_DEAD(state.car)
                and not cmd.IS_CHAR_IN_CAR(state.lance, state.car) then
                cmd.SET_CHAR_OBJ_ENTER_CAR_AS_PASSENGER(state.lance, state.car)
            end
            if cmd.IS_PLAYER_IN_CAR(0, state.car) then
                blips.drop("lance")               -- remove_blip $57
            end
            state.leftBehind = false              -- $56 = 0
        end
    end

    -- The car's own blip, up while the player is out of it and Lance is in it.
    if cmd.IS_PLAYER_IN_CAR(0, state.car) then
        if not cmd.IS_CHAR_IN_CAR(state.lance, state.car) and not state.carBlipUp then
            blips.put("car", cmd.ADD_BLIP_FOR_CAR(state.car))
            state.carBlipUp = true                -- $2122 = 1
        end
    elseif state.carBlipUp then
        blips.drop("car")                         -- remove_blip $2139
        state.carBlipUp = false                   -- $2122 = 0
    end
end

--- The chefs the player left far behind are handed back to the engine
--- (:LAWYER2_9981 to :LAWYER2_10173).
local function releaseFarGoons()
    for index = 1, #LANCE.goons do
        local goon = state.goons[index]
        if goon ~= nil then
            if dead(goon) or not cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_2D(0, goon,
                120.0, 120.0, 0) then
                cmd.MARK_CHAR_AS_NO_LONGER_NEEDED(goon)
                state.goons[index] = nil
            end
        end
    end
end

--- The wait for Lance to get into the car (:LAWYER2_7708 to :LAWYER2_9112), the
--- help lines that go with it, and the two ride voice lines.
---@param m missionContext
local function driveWithLance(m)
    cmd.SET_RADIO_CHANNEL(3, -1)                  -- set_radio_channel 3 -1
    for _, line in ipairs(RIDE.audio) do
        cmd.LOAD_MISSION_AUDIO(line[1], line[2])
    end

    local timerA = m:now()                        -- TIMERA
    local timerB = m:now()                        -- TIMERB
    local helpStage = 0                           -- $2123

    local bothInCar = function()
        return cmd.IS_PLAYER_IN_CAR(0, state.car)
            and cmd.IS_CHAR_IN_CAR(state.lance, state.car)
    end

    while not bothInCar() do
        m:wait(0)

        -- :LAWYER2_7725: how to get in, five and nine seconds in.
        if helpStage == 0 and m:now() - timerA <= 5000 then
            if cmd.GET_CONTROLLER_MODE() == 2 then
                cmd.PRINT_HELP("HELP2A2")
            else
                cmd.PRINT_HELP("HELP2_A")
            end
            helpStage = 1                         -- $2123 = 1
        elseif helpStage == 1 and m:now() - timerA <= 9000 then
            cmd.PRINT_HELP("HELP3")
            helpStage = 2                         -- $2123 = 2
        end

        -- :LAWYER2_7882: Lance's own run down the alley, point by point.
        if not dead(state.lance) then
            if cmd.LOCATE_CHAR_ANY_MEANS_3D(state.lance,
                LANCE.runFrom[1], LANCE.runFrom[2], LANCE.runFrom[3],
                LANCE.runRadius[1], LANCE.runRadius[2], LANCE.runRadius[3], 0) then
                cmd.SET_CHAR_OBJ_RUN_TO_COORD(state.lance,
                    LANCE.runTo[1][1], LANCE.runTo[1][2])
                cmd.SET_CHAR_USE_PEDNODE_SEEK(state.lance, 0)
            end
            for index = 1, LANCE.runSteps do
                local at, to = LANCE.runTo[index], LANCE.runTo[index + 1]
                if cmd.LOCATE_CHAR_ANY_MEANS_3D(state.lance, at[1], at[2], at[3],
                    LANCE.runRadius[1], LANCE.runRadius[2], LANCE.runRadius[3], 0) then
                    cmd.SET_CHAR_OBJ_RUN_TO_COORD(state.lance, to[1], to[2])
                    cmd.SET_CHAR_USE_PEDNODE_SEEK(state.lance, 0)
                end
            end
            -- :LAWYER2_8273: at the car, and it is not wrecked: get in.
            local last = LANCE.runTo[#LANCE.runTo]
            if not cmd.IS_CAR_DEAD(state.car)
                and cmd.LOCATE_CHAR_ANY_MEANS_3D(state.lance,
                    last[1], last[2], last[3],
                    LANCE.runRadius[1], LANCE.runRadius[2], LANCE.runRadius[3], 0) then
                cmd.CLEAR_CHAR_THREAT_SEARCH(state.lance)
                if not cmd.IS_CHAR_IN_CAR(state.lance, state.car) then
                    cmd.SET_CHAR_OBJ_ENTER_CAR_AS_PASSENGER(state.lance, state.car)
                end
            end
        end

        -- The kill count 14@ and the flags $2133..$2135 are written and never
        -- read in the block, so there is nothing to keep for them here.

        keepRideBlips(5.0)
        timerB = runTheGoons(m, timerB)
    end

    -- :LAWYER2_9112: both are in the car, so the ride is on.
    blips.drop("car")                             -- remove_blip $2139
    blips.drop("lance")                           -- remove_blip $57
    -- add_sprite_blip_for_coord 4@ = create_marker 16 at $531 $532 $533
    blips.put("objective", cmd.ADD_SPRITE_BLIP_FOR_COORD(
        RIDE.shopBlip[1], RIDE.shopBlip[2], RIDE.shopBlip[3], RIDE.shopSprite))
    m:wait(1000)                                  -- wait 1000
    if cmd.HAS_MISSION_AUDIO_LOADED(1) then
        cmd.PLAY_MISSION_AUDIO(1)
        cmd.PRINT_NOW("LAW2_16", 4000, 2)         -- print_now 'LAW2_16' time 4000 2
    end
    m:wait(500)                                   -- wait 500
    m:waitUntil(function()
        return cmd.HAS_MISSION_AUDIO_FINISHED(1)
    end)
    if cmd.HAS_MISSION_AUDIO_LOADED(2) then
        cmd.PLAY_MISSION_AUDIO(2)
        cmd.PRINT_NOW("LAW2_17", 2000, 2)         -- print_now 'LAW2_17' time 2000 2
    end
    -- $2122 = 1: the SCM says the car's blip is up right after removing it, and
    -- the flag keeps it from going back up until the player leaves the car
    -- again, which is what the SCM's own test does.
    state.carBlipUp = true
    m:wait(2000)                                  -- wait 2000

    -- switch_car_generator $1832 cars_to_generate_to 0: nothing to switch here,
    -- because $1832 is a generator :INITIAL created (see the note at the top).

    cmd.PRINT_NOW("LAW2_15", 10000, 2)            -- print_now 'LAW2_15' time 10000 2
end

--[[--------------------------------------------------------------------------
    Ammu-Nation
--------------------------------------------------------------------------]]

--- One of the shop window's help beats (:LAWYER2_10530 to :LAWYER2_11199): the
--- camera, the help line, and the window the cross button ends early.
---@param m missionContext
---@param cam number[]
---@param look number[]
---@param key string
---@param before integer milliseconds before the window opens
---@param window integer milliseconds the window stays open
---@return boolean skipped
local function helpBeat(m, cam, look, key, before, window)
    cmd.SET_FIXED_CAMERA_POSITION(cam[1], cam[2], cam[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(look[1], look[2], look[3], 2)
    cmd.PRINT_HELP(key)
    if before > 0 then
        m:wait(before)
    end
    return waitForCross(m, window)
end

--- The drive to Ammu-Nation (:LAWYER2_9344 to :LAWYER2_10333).
---@param m missionContext
local function toAmmuNation(m)
    local timerA = m:now()                        -- TIMERA
    local timerB = m:now()                        -- TIMERB
    local gunHelpShown = false                    -- 7@

    local atTheShop = function()
        return cmd.LOCATE_STOPPED_PLAYER_ANY_MEANS_3D(0,
            RIDE.shop[1], RIDE.shop[2], RIDE.shop[3],
            RIDE.shopRadius[1], RIDE.shopRadius[2], RIDE.shopRadius[3], 0)
    end

    while not atTheShop() do
        m:wait(0)
        keepRideBlips(10.0)
        timerB = runTheGoons(m, timerB)
        releaseFarGoons()

        -- :LAWYER2_10173: "follow the gun blip", flashed once, three seconds in
        -- and turned off two seconds later.
        if not gunHelpShown and m:now() - timerA > 3000 then
            cmd.PRINT_HELP("LAW3_15")
            cmd.FLASH_HUD_OBJECT(8)
            m:waitUntil(function() return m:now() - timerA > 5000 end)
            cmd.FLASH_HUD_OBJECT(-1)
            gunHelpShown = true                   -- 7@ = 1
        end
    end
end

--- The shop window (:LAWYER2_10333 to :LAWYER2_11199): the player is stopped
--- here, walked through the shop's help by fixed camera beats, and sent back to
--- the hotel.
---@param m missionContext
local function theShopWindow(m)
    cmd.LOAD_MISSION_AUDIO(RIDE.hotelAudio.slot, RIDE.hotelAudio.key)
    blips.drop("objective")                       -- remove_blip 4@

    -- if not is_char_dead $853: stop_char_looking $853 - the Ammu-Nation clerk
    -- a shop script this build does not run makes (see the note at the top).

    cmd.SET_PLAYER_CONTROL(0, 0)                  -- set_player_control ... False
    cmd.SET_FIXED_CAMERA_POSITION(RIDE.shopCam[1], RIDE.shopCam[2],
        RIDE.shopCam[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(RIDE.shopLook[1], RIDE.shopLook[2],
        RIDE.shopLook[3], 2)
    cmd.PRINT_HELP("LAW3_11")
    m:wait(1000)                                  -- :LAWYER2_10446, no cross button

    local skipped = waitForCross(m, 2000)         -- :LAWYER2_10476
    if not skipped then
        skipped = helpBeat(m, RIDE.shopCam2, RIDE.shopLook2, "LAW3_12", 500, 3000)
    end
    if not skipped then
        skipped = helpBeat(m, RIDE.shopCam3, RIDE.shopLook3, "LAW3_13", 0, 4000)
    end
    if not skipped then
        skipped = helpBeat(m, RIDE.shopCam4, RIDE.shopLook4, "LAW3_14", 0, 4000)
    end
    if not skipped then
        skipped = helpBeat(m, RIDE.shopCam2, RIDE.shopLook2, "HELP46", 0, 4000)
    end
    if not skipped then
        helpBeat(m, RIDE.shopCam3, RIDE.shopLook3, "HELP47", 0, 4000)
    end

    cmd.SET_PLAYER_CONTROL(0, 1)                  -- set_player_control ... True
    playback.restoreJumpcut()                     -- restore_camera_jumpcut
    cmd.SET_CAMERA_BEHIND_PLAYER()                -- set_camera_behind_player
    -- add_blip_for_coord 4@ = create_checkpoint_at 242.6 -1281.2 10.0
    blips.put("objective", cmd.ADD_BLIP_FOR_COORD(
        RIDE.hotelBlip[1], RIDE.hotelBlip[2], RIDE.hotelBlip[3]))
    cmd.PRINT_NOW("LAW2_10", 15000, 2)            -- print_now 'LAW2_10' time 15000 2
end

--[[--------------------------------------------------------------------------
    Back to the hotel
--------------------------------------------------------------------------]]

--- The drive back (:LAWYER2_11306 to :LAWYER2_12037), until the car is at the
--- hotel with both of them sitting in it.
---@param m missionContext
local function toTheHotel(m)
    local timerB = m:now()                        -- TIMERB

    local inTheHotelBox = function(box)
        return cmd.IS_CAR_IN_AREA_3D(state.car, box[1], box[2], box[3],
                   box[4], box[5], box[6], 0)
            and cmd.IS_CHAR_SITTING_IN_CAR(state.lance, state.car)
            and cmd.IS_PLAYER_SITTING_IN_CAR(0, state.car)
    end

    while not inTheHotelBox(RIDE.hotelArea) do
        m:wait(0)
        -- :LAWYER2_11435: the wider box ends the drive as well.
        if inTheHotelBox(RIDE.hotelArea2) then
            break
        end
        keepRideBlips(10.0)
        timerB = runTheGoons(m, timerB)
    end
end

--- The arrival, Lance's goodbye, and the car's own drive away
--- (:LAWYER2_12037 to :LAWYER2_13301).
---@param m missionContext
local function arriveAtTheHotel(m)
    playback.fade(500, 0)                         -- do_fade 0 500
    waitForFade(m)
    cmd.SET_PLAYER_CONTROL(0, 0)                  -- set_player_control ... False
    cmd.SWITCH_WIDESCREEN(1)                      -- switch_widescreen 1
    -- get_car_heading $2146 = car $26 is read into a global nothing else uses.

    local fromTheSouth = false                    -- $2142
    if cmd.IS_CAR_IN_AREA_3D(state.car, RIDE.hotelArea[1], RIDE.hotelArea[2],
        RIDE.hotelArea[3], RIDE.hotelArea[4], RIDE.hotelArea[5],
        RIDE.hotelArea[6], 0) then
        if not cmd.IS_CAR_DEAD(state.car) then
            cmd.SET_CAR_CRUISE_SPEED(state.car, 0.0)
            cmd.SET_CAR_DRIVING_STYLE(state.car, 3)
            cmd.CLEAR_AREA(232.1, -1323.4, 10.9, 40.0, 1)
            cmd.SET_CAR_COORDINATES(state.car, RIDE.arriveCarA.x,
                RIDE.arriveCarA.y, RIDE.arriveCarA.z)
            cmd.SET_CAR_HEADING(state.car, RIDE.arriveCarA.heading)
            cmd.SET_CAR_CRUISE_SPEED(state.car, 20.0)
            cmd.CAR_GOTO_COORDINATES(state.car, RIDE.arriveTarget[1],
                RIDE.arriveTarget[2], RIDE.arriveTarget[3])
            cmd.CLEAR_AREA(242.2, -1279.9, 10.9, 20.0, 1)
            cmd.CLEAR_AREA(247.264, -1281.5081, 10.495, 40.0, 0)
            cmd.SET_FIXED_CAMERA_POSITION(RIDE.arriveCamA[1], RIDE.arriveCamA[2],
                RIDE.arriveCamA[3], 0.0, 0.0, 0.0)
            cmd.POINT_CAMERA_AT_POINT(RIDE.arriveLookA[1], RIDE.arriveLookA[2],
                RIDE.arriveLookA[3], 2)
            fromTheSouth = true                   -- $2142 = 1
        end
    elseif not cmd.IS_CAR_DEAD(state.car) then
        cmd.SET_CAR_CRUISE_SPEED(state.car, 0.0)
        cmd.SET_CAR_DRIVING_STYLE(state.car, 3)
        cmd.CLEAR_AREA(246.3, -1257.7, 10.9, 40.0, 1)
        cmd.SET_CAR_COORDINATES(state.car, RIDE.arriveCarB.x,
            RIDE.arriveCarB.y, RIDE.arriveCarB.z)
        cmd.SET_CAR_HEADING(state.car, RIDE.arriveCarB.heading)
        cmd.SET_CAR_CRUISE_SPEED(state.car, 20.0)
        cmd.CAR_GOTO_COORDINATES(state.car, RIDE.arriveTarget[1],
            RIDE.arriveTarget[2], RIDE.arriveTarget[3])
        cmd.CLEAR_AREA(242.2, -1279.9, 10.9, 20.0, 1)
        cmd.CLEAR_AREA(247.264, -1281.5081, 10.495, 40.0, 0)
        cmd.SET_FIXED_CAMERA_POSITION(RIDE.arriveCamB[1], RIDE.arriveCamB[2],
            RIDE.arriveCamB[3], 0.0, 0.0, 0.0)
        cmd.POINT_CAMERA_AT_POINT(RIDE.arriveLookB[1], RIDE.arriveLookB[2],
            RIDE.arriveLookB[3], 2)
    end

    playback.fade(1000, 1)                        -- do_fade 1 1000
    m:wait(3000)                                  -- wait 3000
    if not cmd.IS_CAR_DEAD(state.car) then
        cmd.SET_CHAR_OBJ_LEAVE_CAR(state.player, state.car)
    end
    m:wait(1300)                                  -- wait 1300
    if not dead(state.lance) then
        cmd.SET_CHAR_SHUFFLE_INTO_DRIVERS_SEAT(state.lance)
    end

    -- :LAWYER2_12659: the goodbye camera, from the side the car came in.
    if not fromTheSouth then
        cmd.SET_FIXED_CAMERA_POSITION(RIDE.goodbyeCamA[1], RIDE.goodbyeCamA[2],
            RIDE.goodbyeCamA[3], 0.0, 0.0, 0.0)
        cmd.POINT_CAMERA_AT_POINT(RIDE.goodbyeLookA[1], RIDE.goodbyeLookA[2],
            RIDE.goodbyeLookA[3], 2)
    else
        cmd.SET_FIXED_CAMERA_POSITION(RIDE.goodbyeCamB[1], RIDE.goodbyeCamB[2],
            RIDE.goodbyeCamB[3], 0.0, 0.0, 0.0)
        cmd.POINT_CAMERA_AT_POINT(RIDE.goodbyeLookB[1], RIDE.goodbyeLookB[2],
            RIDE.goodbyeLookB[3], 2)
    end
    if not dead(state.lance) then
        cmd.PLAYER_LOOK_AT_CHAR_ALWAYS(0, state.lance)
        cmd.CHAR_LOOK_AT_CHAR_ALWAYS(state.lance, state.player)
    end

    m:wait(1000)                                  -- wait 1000
    if cmd.HAS_MISSION_AUDIO_LOADED(RIDE.hotelAudio.slot) then
        cmd.PLAY_MISSION_AUDIO(RIDE.hotelAudio.slot)
    end
    cmd.PRINT_NOW(RIDE.hotelAudio.key, 4000, 2)   -- print_now 'LAW2_5' time 4000 2
    m:wait(4000)                                  -- wait 4000

    -- :LAWYER2_12842: the car drives off on its own, and the scene ends.
    if not cmd.IS_CAR_DEAD(state.car) then
        cmd.CLEAR_AREA(200.2, -1460.3, 10.9, 40.0, 0)
        cmd.CLEAR_AREA(242.2, -1279.9, 10.9, 40.0, 0)
        cmd.CLEAR_AREA_OF_CARS(213.4, -1376.9, 0.0, 279.7, -1216.2, 30.0)
        if not fromTheSouth then
            cmd.SET_FIXED_CAMERA_POSITION(RIDE.departCamA[1], RIDE.departCamA[2],
                RIDE.departCamA[3], 0.0, 0.0, 0.0)
            cmd.POINT_CAMERA_AT_POINT(RIDE.departLookA[1], RIDE.departLookA[2],
                RIDE.departLookA[3], 2)
        else
            cmd.SET_FIXED_CAMERA_POSITION(RIDE.departCamB[1], RIDE.departCamB[2],
                RIDE.departCamB[3], 0.0, 0.0, 0.0)
            cmd.POINT_CAMERA_AT_POINT(RIDE.departLookB[1], RIDE.departLookB[2],
                RIDE.departLookB[3], 2)
        end
        cmd.CAR_GOTO_COORDINATES(state.car, RIDE.depart[1], RIDE.depart[2],
            RIDE.depart[3])
        cmd.SET_CAR_CRUISE_SPEED(state.car, RIDE.departSpeed)
        cmd.SET_CAR_DRIVING_STYLE(state.car, RIDE.departStyle)
        if not dead(state.lance) then
            cmd.STOP_CHAR_LOOKING(state.lance)
        end
    end

    -- :LAWYER2_13150: wait for the car to arrive, four seconds at most.
    local started = m:now()                       -- TIMERB = 0
    local arrived = false
    while true do
        if cmd.LOCATE_CAR_3D(state.car, RIDE.depart[1], RIDE.depart[2],
            RIDE.depart[3], RIDE.departRadius[1], RIDE.departRadius[2],
            RIDE.departRadius[3]) then
            arrived = true
            break
        end
        m:wait(0)
        if m:now() - started > RIDE.departTimeout then
            break
        end
    end

    if arrived then
        cmd.STOP_PLAYER_LOOKING(0)                -- :LAWYER2_13296
    end
    playback.restoreJumpcut()                     -- restore_camera_jumpcut
    cmd.DELETE_CAR(state.car)                     -- delete_car $26
    state.car = nil
end

--[[--------------------------------------------------------------------------
    The pass
--------------------------------------------------------------------------]]

--- The pass block (:LAWYER2_13332): the wanted level, the progress, and the
--- pass itself, which is the 200 the SCM pays with 'M_PASS'.
---@param m missionContext
local function passTheMission(m)
    cmd.CLEAR_WANTED_LEVEL(0)                     -- clear_wanted_level $player_char
    cmd.PLAYER_MADE_PROGRESS(1)                   -- player_made_progress 1

    -- start_new_script @LAW3 is the story's hand-over: core/campaign.lua offers
    -- LAWYER3 once this mission is passed, and a mission must not start another
    -- one from its own teardown.

    -- $passed_LAW2_Back_Alley_Brawl = 1, play_mission_passed_tune 1,
    -- print_with_number_big 'M_PASS' number 200 time 5000 style 1, add_score 200
    -- and register_mission_passed 'LAW_2': core/mission.lua's pass records the
    -- save and puts the passed screen up with the 200 and the score from
    -- `money` below.
    m:passed()
end

--[[--------------------------------------------------------------------------
    The way back out

    The SCM's cleanup (:LAWYER2_13398) and the restore every exit needs:
    control, the widescreen bars, the camera, the blips, the pickup, the door,
    streaming, the weather and the models. It is safe to run twice, so the
    framework can run it for a body that failed part-way.
--------------------------------------------------------------------------]]

local function restoreWorld()
    blips.clearAll()

    if state.cutscene then
        cutscene.clear()                          -- clear_cutscene
        state.cutscene = false
    end

    if state.pickup ~= nil then
        cmd.REMOVE_PICKUP(state.pickup)           -- remove_pickup 10@
        state.pickup = nil
    end

    -- $1013: the door the mission made, whichever of the two it is now. The SCM
    -- leaves the closed one in the world because the 'SHIT' script owns it;
    -- there is no such script here, so the mission takes its own door away.
    if state.door ~= nil then
        cmd.DELETE_OBJECT(state.door)             -- delete_object $1013
        state.door = nil
    end

    cmd.SET_PLAYER_CONTROL(0, 1)                  -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                      -- switch_widescreen 0
    cmd.STOP_PLAYER_LOOKING(0)                    -- stop_char_looking $player_actor
    playback.restoreJumpcut()                     -- restore_camera_jumpcut
    cmd.SET_MUSIC_DOES_FADE(1)                    -- set_music_does_fade 1
    -- The shop window flashes hud object 8 for a couple of seconds; a failure
    -- inside that window would otherwise leave it flashing.
    cmd.FLASH_HUD_OBJECT(-1)                      -- flash_hud_object -1

    cmd.SWITCH_RUBBISH(1)                         -- switch_rubbish 1
    cmd.SWITCH_STREAMING(1)                       -- switch_streaming 1
    cmd.SWITCH_WORLD_PROCESSING(1)                -- switch_world_processing 1
    cmd.RELEASE_WEATHER()                         -- release_weather
    cmd.CLEAR_EXTRA_COLOURS(0)                    -- clear_extra_colours 0

    cmd.CLEAR_MISSION_AUDIO(1)                    -- clear_mission_audio 1
    cmd.CLEAR_MISSION_AUDIO(2)                    -- clear_mission_audio 2

    -- unload_special_character for every slot the mission used. The slots are
    -- the engine's own, so unloading one that is not loaded does nothing.
    for slot = 1, #CLUB.chars do
        cmd.UNLOAD_SPECIAL_CHARACTER(slot)
    end
    -- mark_model_as_no_longer_needed 141, 266, 274, 258 and 263 (:LAWYER2_13398)
    -- and the two sets' special models.
    for _, model in ipairs({ LANCE.carModel, 266, 274, CHEF.pickupModel, 263,
                             295, 296, 297, 298 }) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    end

    state.chef = nil
    state.lance = nil
    state.car = nil
    state.bike = nil
    state.goons = {}
    state.player = nil
    state.leftBehind = false
    state.carBlipUp = false
    state.chaseStarted = false
    state.chefReturning = false
end

--[[--------------------------------------------------------------------------
    The mission
--------------------------------------------------------------------------]]

---@param m missionContext
local function body(m)
    state.player = cmd.GET_PLAYER_CHAR(0)
    -- The SCM's own zeroing at :LAWYER2_36: 8@, $56 and $2122 are the flags the
    -- ride reads, and 12@ the chef's walk back to his post.
    state.leftBehind = false
    state.carBlipUp = false
    state.chaseStarted = false
    state.chefReturning = false

    prepareOffice(m)
    playOfficeScene(m)
    openTheAlley(m)
    toTheClub(m)
    arriveAtTheClub(m)
    playClubScene(m)
    meetTheChef(m)
    takeThePhone(m)
    playLanceScene(m)
    giveTheGun(m)
    driveWithLance(m)
    toAmmuNation(m)
    theShopWindow(m)
    toTheHotel(m)
    arriveAtTheHotel(m)
    passTheMission(m)
end

local back_alley_brawl = {}

--- The mission, as core/mission.lua runs it. The id is the SCM's own script
--- name, so a save says the same thing it always did; the money is the SCM's
--- print_with_number_big 'M_PASS' number 200 / add_score 200.
local def = {
    id = "LAWYER2",
    title = "Back Alley Brawl",
    money = 200,
    body = body,
    fail = failReason,
    cleanup = restoreWorld,
}

--- Starts the mission. A story calls this from its own thread and the mission
--- runs in it; from the console (`lua run ...start()`) there is no script
--- thread to wait in, so it is given one, the way script.startMission gives a
--- file one.
function back_alley_brawl.start()
    local co, isMain = coroutine.running()
    if co ~= nil and not isMain then
        mission.run(def)
        return
    end
    scheduler.start(function()
        mission.run(def)
    end, "lua:story/vice/missions/back_alley_brawl", true, true)
end

return back_alley_brawl
