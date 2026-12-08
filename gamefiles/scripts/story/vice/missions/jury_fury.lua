-- Jury Fury: mission 5 of the Vice City story, main.scm's :LAWYER3 block
-- (data/main.txt line 35883), written out top to bottom. Every step keeps the
-- SCM line it came from next to it, so the two can be read side by side.
--
--   local jury_fury = require("story.vice.missions.jury_fury")
--   jury_fury.start()
--
-- starts it on its own; from a story, `start()` runs the mission in the
-- caller's thread instead. story/vice/main.lua has it in its programme:
--
--   vice:mission{ id = "LAWYER3", requires = "LAWYER2", ..., start = jury_fury.start }
--
-- The mission is one cutscene, one short street scene, and then a loop over two
-- jurors:
--
--   * Ken's office, the LAW_3 cutscene. It is the same room and the same two
--     characters as the LAW_1A of mission 3, and the same four office models.
--     The player is put at the office door, on his own, and the SCM never
--     undresses him for it: the LAW_3 cast carries its own Tommy.
--   * The street outside: the lawyer - a man in a car with his driver - is
--     walked to the car, the driver gets out and runs, and the radar is pointed
--     at the jury. Nothing here is the player's to do; he watches a scene.
--   * The two jurors, and this is the mission. The first sits in his car on the
--     far side of Washington Beach with a friend beside him: the player wrecks
--     the car (or the scene does it for him, with a car that rams it), the juror
--     bails out and the scene that follows scares him off on foot. The second
--     is parked in a car up in Vice Point with the same fate. `$2153` counts
--     the ones scared, and two of them is the pass.
--
-- The three blips the SCM put up - `$2157` above the first juror, `$2158` above
-- the second juror's car, and `$2165` the coordinate marker at `$540..$542` -
-- are created once each here, and taken down on every way out (`markers`). No
-- wait loop adds one; that is what made the old conversions flicker.
--
-- What the SCM does that this build has no Lua route for, and what happens
-- instead:
--   * `start_new_script @LAW4` and `$867 = 1` in the pass block: the hand-over
--     to the next lawyer mission belongs to the story (core/campaign.lua offers
--     LAWYER4 once this is passed), and a mission must not start another one
--     from its own teardown.
--   * `$passed_LAW3_Jury_Fury = 1` and `register_mission_passed 'LAW_3'`: the
--     save records the pass in core/mission.lua, keyed by this mission's id.
--   * `$2164`, initialised in the SCM's opening and never read again, is not a
--     local here. `$2168..$2170` and `$2171..$2176` are the SCM's scratch for
--     two coordinate reads, and are plain Lua values below.

local mission = require("core.mission")
local cutscene = require("core.cutscene")

--[[--------------------------------------------------------------------------
    The office: LAW_3
--------------------------------------------------------------------------]]

-- The cutscene's own set, and where the player is left standing: the door of
-- Ken's office, which is also the mission's contact point in the story. The
-- set and the door are half the map apart in the SCM's data and both are used
-- as given. `cutscene.object` takes 109 and 110 as plain models and 295..298 as
-- LOAD_SPECIAL_MODEL slots; the fan turns all through the scene, so its
-- animation loops (the third field of a cast entry).
local OFFICE = {
    scene = { x = 140.6, y = -1367.4, z = 13.1 },
    door = { x = 119.0, y = -826.8, z = 9.8, heading = 60.0, radius = 0.5 },
    cutscene = "LAW_3",
    offset = { 141.441, -1366.722, 12.163 },

    -- load_mission_audio 'MONO15' as 1: the cutscene's own track, played after
    -- the fade when the player sat through it.
    audio = { slot = 1, key = "MONO15" },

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
    cast = {
        { 109, "CSPLAY" },
        { 110, "CSKEN" },
        { 295, "LWCHARA" },
        { 296, "LWCHARB" },
        { 297, "LCFAN", true },
        { 298, "LAWDOOR" },
    },

    -- The lines, each at the millisecond the SCM waited for: LAW3_A at 3008,
    -- then LAW3_B at 9424, and so on to LAW3_N at 49133.
    lines = {
        { 3008, "LAW3_A" },
        { 9424, "LAW3_B" },
        { 13402, "LAW3_C" },
        { 15408, "LAW3_D" },
        { 18308, "LAW3_E" },
        { 22306, "LAW3_F" },
        { 24656, "LAW3_G" },
        { 26240, "LAW3_H" },
        { 30832, "LAW3_I" },
        { 33842, "LAW3_J" },
        { 38624, "LAW3_K" },
        { 40752, "LAW3_L" },
        { 43488, "LAW3_M" },
        { 49133, "LAW3_N" },
    },

    -- The clock reads of the SCM's last two waits: the subtitles clear at 51776
    -- and the fade out begins at 52896.
    clearLinesAt = 51776,
    fadeOutAt = 52896,
}

--[[--------------------------------------------------------------------------
    The street outside the office
--------------------------------------------------------------------------]]

-- load_scene 117.1 -825.6 9.8: the road the lawyer is driven away on. 0@ is the
-- car (model 196, at 95.8 -843.2, heading 316), 15@ the driver created inside
-- it (model 64, ped type 4, personality 39 once he is out), and 1@ the lawyer
-- on the pavement (model 27, waiting in anim 3 for three seconds). The two
-- shots are the car at the kerb and then the office door.
local STREET = {
    scene = { x = 117.1, y = -825.6, z = 9.8 },
    audio = { slot = 1, key = "LAW3_24" },
    line = "LAW3_24",
    lineMs = 3000,
    lineStyle = 2,

    car = {
        model = 196,
        x = 95.8, y = -843.2, z = 10.0,
        heading = 316.0,
        clearRadius = 20.0,
        cruise = 40.0,
        style = 3,
        forward = 20.0,
    },
    driver = {
        model = 64,
        personality = 39,
        runX = 137.6, runY = -786.9,
    },
    lawyer = {
        model = 27,
        x = 113.7, y = -825.0, z = 9.7,
        heading = 67.0,
        waitAnim = 3,
        waitMs = 3000,
        walkX = 104.0, walkY = -819.8,
    },

    cam1 = { 110.714, -816.945, 14.589 },
    look1 = { 111.238, -817.658, 14.123 },
    cam2 = { 110.834, -827.258, 12.204 },
    look2 = { 111.632, -826.843, 11.761 },

    -- The two "wait TIMERA <= 3000" windows of the scene.
    wait = 3000,

    -- add_sprite_blip_for_coord $2165 = create_marker 18 at $540 $541 $542,
    -- which :INITIAL set to 202.7 -474.1 10.1 (data/main.txt line 27249).
    marker = { x = 202.7, y = -474.1, z = 10.1, sprite = 18 },

    -- create_pickup 3@ = create_pickup 265 type 3, for the lawyer if he is run
    -- over while he walks.
    item = { model = 265, type = 3 },
}

--[[--------------------------------------------------------------------------
    The first juror, and the crash
--------------------------------------------------------------------------]]

-- $2147: the juror. Model 16, ped type 4, health 300, personality 39, and only
-- the player may hurt him. $2157 is the blip above him.
--
-- $2159: his car. Model 175, locked, very heavy, and its tyres do not burst.
-- $2149 is the friend who stands with him and runs off when it starts.
--
-- The crash is $2161 (model 213) with its own driver (11@, model 112,
-- personality 14), coming down the road and ramming the juror's car: one tyre
-- bursts, both boots pop, and the two pickups (12@, 13@) fall out of the back
-- of the ramming car at 250 and 500 milliseconds.
local JUROR1 = {
    model = 16,
    x = 191.4, y = -1026.7, z = 9.4,
    heading = 202.0,
    health = 300,
    personality = 39,
    healthAfterHit = 299,

    -- The distances that wake him up and then wreck his nerve, and the health
    -- readings the SCM asks the car for.
    wakeRadius = 30.0,
    nearRadius = 20.0,
    carWakeHealth = 700,
    carHomeHealth = 600,

    car = {
        model = 175,
        x = 189.3, y = -1033.0, z = 9.4,
        heading = 261.0,
        clearRadius = 4.0,
        homeBox = 2.0,                    -- locate_car_3d ... radius 2.0 2.0 2.0
        style = 3,
        gotoX = 202.8, gotoY = -1035.7, gotoZ = 10.1,
        gotoSpeed = 50.0,
    },

    friend = {
        model = 38,
        x = 191.6, y = -1028.0, z = 9.4,
        personality = 39,
        runX = 227.2, runY = -1040.8,
    },

    -- The car the player is taken out of if he is parked on the juror: the box
    -- around 197.1 -1033.8 10.2, and where he is put instead.
    parkBox = { 197.1, -1033.8, 10.2, 8.0, 6.0, 4.0 },
    parkX = 201.9, parkY = -1020.8, parkZ = 9.4,
    parkHeading = 180.0,

    crash = {
        model = 213,
        x = 208.8, y = -1008.1, z = 9.5,
        heading = 165.0,
        cruise = 40.0,
        forward = 19.0,
        style = 3,
        gotoX = 203.5, gotoY = -1037.7, gotoZ = 10.1,
        driverModel = 112,
        driverPersonality = 14,
        offset = { 0.0, -3.0, 0.0 },      -- get_offset_from_car_in_world_coords

        cam = { 183.803, -1029.408, 11.956 },
        look = { 184.615, -1029.963, 11.78 },
        afterCam = { 206.657, -1030.3979, 13.139 },
        afterLook = { 206.057, -1031.136, 12.829 },

        -- The windows of the crash, in the SCM's own order.
        wait1 = 1200,
        wait2 = 250,
        wait3 = 500,
        wait4 = 1500,
        wait5 = 4000,
    },
}

-- The three lines the SCM plays while the juror's car is wrecked under him, in
-- mission audio slot 2, at car health 950, 850 and 750 ($2167 counts them).
local CAR_LINES = {
    { 950, "LAW3_11" },
    { 850, "LAW3_13" },
    { 750, "LAW3_12" },
}
local CAR_LINE_SLOT = 2

-- The weapons the SCM counts as a beating (46, 40 and 39), three hits and he is
-- scared; each of the three is counted once (5@, 6@, 7@ into $2163).
local MELEE_WEAPONS = { 46, 40, 39 }
local MELEE_HITS_TO_SCARE = 3

-- The words the loop says: 'LAW3_7' when the two are revealed, 'HELP23' with
-- the hud icon flashing, then 'HELP40' and, five seconds later, 'HELP53';
-- 'LAW3_9' is the line that tells the player the juror is scared, and 'LAW3_8'
-- is the one it says when he is lost.
local WORDS = {
    jurors = "LAW3_7",
    jurorsMs = 15000,
    jurorsStyle = 2,
    revealMs = 4000,
    help = "HELP23",
    hudIcon = 8,
    hudFlashMs = 2000,
    helpFollow = "HELP40",
    helpLater = "HELP53",
    helpLaterMs = 5000,
    scared = "LAW3_9",
    scaredMs = 4000,
    scaredMsAgain = 6000,
    lost = "LAW3_8",
    lostMs = 5000,
}

-- The six lines a scared juror says: $2160 picks one, and gosub @LAWYER3_8310
-- loads it into mission audio slot 1. The SCM re-rolled it after every scene,
-- so the next juror says something else.
local JUROR_LINES = {
    "LAW3_1", "LAW3_2", "LAW3_3", "LAW3_4", "LAW3_5", "LAW3_6",
}
local JUROR_LINE_MS = 3000

--[[--------------------------------------------------------------------------
    The first juror's scare: gosub @LAWYER3_8492
--------------------------------------------------------------------------]]

-- He is taken to a quiet corner, taken off the record, put back on his feet and
-- runs: where the scene is staged, where the player stands, where the juror is
-- created again, and where he runs to. load_mission_audio 'LAW3_22' as 2 plays
-- while he goes.
local SCARE = {
    scene = { x = 204.5, y = -1007.6, z = 9.4 },
    player = { x = 202.7, y = -1016.4, z = 9.6, heading = 0.0 },
    juror = { x = 204.5, y = -1007.6, z = 9.4 },
    runX = 215.6, runY = -958.6,
    cam = { 203.625, -1010.455, 10.988 },
    look = { 203.922, -1009.509, 10.862 },
    audio = { slot = 2, key = "LAW3_22" },
    runMs = 5000,
    fadeMs = 500,
}

--[[--------------------------------------------------------------------------
    The second juror
--------------------------------------------------------------------------]]

-- $2166: his car. Model 135, at 536.4 217.4 13.6, heading 270, locked, very
-- heavy and stopped, with $2158 as the blip above it. $2148 is the juror
-- himself, created when the car is done for: model 42, ped type 4, at
-- 551.8 194.5 13.6, heading 35.
--
-- The scene puts the player at 542.0 207.8 13.8, facing 225, moves the car out
-- of the way if it stands within 4 x 4 of 551.8 194.5, and shoots it twice:
-- the juror as the player walks up, then the shot he runs off on.
local JUROR2 = {
    model = 42,
    x = 551.8, y = 194.5, z = 13.6,
    heading = 35.0,
    runX = 535.7, runY = 177.3,

    car = {
        model = 135,
        x = 536.4, y = 217.4, z = 13.6,
        heading = 270.0,
        cruise = 0.0,
        health = 600,                     -- :LAWYER3_7098, dead or not
        clearRadius = 4.0,
        boxX = 4.0, boxY = 4.0,
        parkX = 541.7, parkY = 196.0, parkZ = 13.8,
    },

    scene = { x = 551.8, y = 194.5, z = 13.6 },
    player = { x = 542.0, y = 207.8, z = 13.8, heading = 225.0 },
    nearRadius = 20.0,

    cam1 = { 553.126, 190.922, 15.789 },
    look1 = { 552.636, 191.782, 15.65 },
    cam2 = { 548.683, 203.05, 13.808 },
    look2 = { 548.314, 202.122, 13.859 },

    -- load_mission_audio 'LAW3_20' as 2, print_now 'LAW3_20' 15000 2 as the
    -- player comes near, then 'LAW3_21' and 'LAW3_23' in the scene itself.
    audio = { slot = 2, key = "LAW3_20" },
    text = "LAW3_21",
    textMs = 3000,
    textStyle = 2,
    afterKey = "LAW3_23",
    nearMs = 15000,

    -- The waits of the scene, in the SCM's own order.
    fadeMs = 500,
    wait1 = 1500,
    wait2 = 1500,
    wait3 = 3000,
}

--[[--------------------------------------------------------------------------
    The mission's own state

    The SCM's locals: 0@ the lawyer's car, 1@ the lawyer, 15@ his driver, 11@
    the crash driver, 2@/4@/5@/6@/7@/8@/9@/10@/14@ the flags, 3@/12@/13@ the
    three pickups, $2147..$2167 the characters, cars and counters. `$2153` is
    `scared`, the count of jurors scared so far, and two of them is the pass.
--------------------------------------------------------------------------]]

local JURORS_TO_SCARE = 2

local state = {}

--- The SCM's opening, which zeroed every one of its locals (:LAWYER3_36). The
--- handles are the mission's own and start empty; the flags are what a second
--- run through `start()` has to see at zero.
local function resetState()
    state.player = nil

    state.cutscene = false

    state.lawyerCar = nil                  -- 0@
    state.lawyer = nil                     -- 1@
    state.driver = nil                     -- 15@
    state.pickupLawyer = nil               -- 3@

    state.juror1 = nil                     -- $2147
    state.juror1Car = nil                  -- $2159
    state.friend = nil                     -- $2149
    state.crashCar = nil                   -- $2161
    state.crashDriver = nil                -- 11@
    state.pickupCar1 = nil                 -- 12@
    state.pickupCar2 = nil                 -- 13@

    state.juror2Car = nil                  -- $2166
    state.juror2 = nil                     -- $2148

    state.blipJuror1 = nil                 -- $2157
    state.blipJuror2 = nil                 -- $2158
    state.blipCoord = nil                  -- $2165

    state.woken = false                    -- 14@
    state.chatting = false                 -- 8@
    state.juror1Bailed = false             -- 9@
    state.friendFled = false               -- 10@
    state.juror2Noticed = false            -- 2@
    state.lawyerDropped = false            -- 4@

    state.juror1Hits = { false, false, false }  -- 5@ 6@ 7@
    state.hitCount = 0                     -- $2163
    state.toldToGetIn = false              -- $2150
    state.juror1ToldToGetIn = false        -- $2151
    state.helpState = 0                    -- $2152
    state.helpAt = 0                       -- TIMERA
    state.scared = 0                       -- $2153
    state.juror1Scared = false             -- $2154
    state.juror2Scared = false             -- $2155
    state.line = 0                         -- $2160
    state.juror1EnteredCar = false         -- $2162
    state.damageStep = 0                   -- $2167
end

resetState()

--[[--------------------------------------------------------------------------
    The blips
--------------------------------------------------------------------------]]

local markers = {}

--- REMOVE_BLIP for one blip and forgetting it, so a second call does nothing.
---@param field string
local function dropBlip(field)
    local blip = state[field]
    if blip ~= nil then
        cmd.REMOVE_BLIP(blip)
        state[field] = nil
    end
end

--- remove_blip $2157: the blip above the first juror.
function markers.dropJuror1()
    dropBlip("blipJuror1")
end

--- remove_blip $2158: the blip above the second juror's car.
function markers.dropJuror2()
    dropBlip("blipJuror2")
end

--- remove_blip $2165: the coordinate marker the street scene put up.
function markers.dropCoord()
    dropBlip("blipCoord")
end

--- Every blip this mission owns, for the failure path and the pass.
function markers.dropAll()
    markers.dropJuror1()
    markers.dropJuror2()
    markers.dropCoord()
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

--- IS_CHAR_DEAD, with a handle this mission has let go answering dead: the
--- SCM kept $2147 in its variable after `delete_char` and every guard it wrote
--- tested exactly that ("a handle that no longer names a character is dead").
---@param handle integer|nil
---@return boolean
local function dead(handle)
    return handle == nil or cmd.IS_CHAR_DEAD(handle) == true
end

--- IS_CAR_DEAD, the same for a car.
---@param handle integer|nil
---@return boolean
local function wrecked(handle)
    return handle == nil or cmd.IS_CAR_DEAD(handle) == true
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

--- Builds a cutscene's objects from its cast: `name` is loaded, the offset and
--- the near clip set, then each object created with its animation. The third
--- field of a cast entry marks an animation the SCM set to loop, which
--- SET_CUTSCENE_ANIM_TO_LOOP has to be told before the object is given it.
---@param name string
---@param offset number[]
---@param cast table[]
local function buildCutscene(name, offset, cast)
    cutscene.load(name)
    cutscene.offset(offset[1], offset[2], offset[3])
    cutscene.nearClip(0.1)
    for _, member in ipairs(cast) do
        if member[3] then
            cutscene.loop(member[2])
        end
        cutscene.object(member[1], member[2])
    end
    state.cutscene = true
end

--- Says every line at its mark: the SCM's
--- "if N > $cut_scene_time ... wait 0 ... print_now" loops, one after another.
---@param lines table[]
local function sayLines(lines)
    for _, line in ipairs(lines) do
        cutscene.untilTime(line[1])
        cutscene.say(line[2], 10000)
    end
end

--- The line the chosen $2160 names.
---@return string
local function jurorLine()
    return JUROR_LINES[(state.line % #JUROR_LINES) + 1]
end

--- $2160 = random_int_in_ranges 0 6 and gosub @LAWYER3_8310: one of the six
--- juror replies, loaded into mission audio slot 1.
local function pickJurorLine()
    state.line = cmd.GENERATE_RANDOM_INT_IN_RANGE(0, #JUROR_LINES)
    cmd.LOAD_MISSION_AUDIO(1, jurorLine())
end

--- print_now of the line pickJurorLine chose (style 1, the SCM's own).
local function sayJurorLine()
    cmd.PRINT_NOW(jurorLine(), JUROR_LINE_MS, 1)
end

--[[--------------------------------------------------------------------------
    Failure

    The SCM fails this mission for three things, and all three are the same
    print: `print_now 'LAW3_8' time 5000 2` and then `goto @LAWYER3_8049`, which
    is M_FAIL. They are checked where the SCM checks them - at the top of the
    mission loop, in every window of the crash, and around the car-damage lines
    - and not in a `fail` callback, because a juror is deleted and re-created
    during his own scene and a handle that is momentarily gone is not a lost
    juror. The player being wasted or busted is the framework's own check.
--------------------------------------------------------------------------]]

--- print_now 'LAW3_8' time 5000 2, then M_FAIL.
---@param m missionContext
---@param why string
local function jurorLost(m, why)
    cmd.PRINT_NOW(WORDS.lost, WORDS.lostMs, 2)
    m:fail(why)
end

--- The two checks the crash scene makes in every one of its windows:
--- is_char_dead $2147 and is_char_leaving_vehicle_to_die $2147.
---@param m missionContext
local function checkJuror1(m)
    if state.juror1 == nil then
        return
    end
    if cmd.IS_CHAR_DEAD(state.juror1)
        or cmd.IS_CHAR_LEAVING_VEHICLE_TO_DIE(state.juror1) then
        jurorLost(m, "the juror is dead")
    end
end

--[[--------------------------------------------------------------------------
    The office
--------------------------------------------------------------------------]]

--- The block's opening (:LAWYER3_36 to :LAWYER3_321): the text, the cast and
--- the set, and every local at zero.
---@param m missionContext
local function prepareOffice(m)
    resetState()

    cmd.SCRIPT_NAME("LAWYER3")                     -- script_name 'LAWYER3'
    m:wait(0)                                      -- wait 0
    cmd.LOAD_MISSION_TEXT("LAWYER3")               -- load_mission_text 'LAWYER3'
    cmd.SET_SHORTCUT_DROPOFF_POINT_FOR_MISSION(110.6, -824.2, 9.6, 327.9)
    cmd.CLEAR_HELP()                               -- clear_help

    cmd.LOAD_MISSION_AUDIO(OFFICE.audio.slot, OFFICE.audio.key)  -- load_mission_audio 'MONO15' as 1
    cmd.SET_AREA_VISIBLE(6)                        -- set_area_visible 6
    for _, char in ipairs(OFFICE.chars) do
        cmd.LOAD_SPECIAL_CHARACTER(char[1], char[2])
    end
    for _, model in ipairs(OFFICE.models) do
        cmd.LOAD_SPECIAL_MODEL(model[1], model[2])
    end
    cmd.LOAD_ALL_MODELS_NOW()                      -- load_all_models_now

    -- The SCM waited in two groups; one wait for everything is the same.
    waitForChars(m, OFFICE.chars)
    waitForModels(m, { 295, 296, 297, 298 })

    cmd.LOAD_SCENE(OFFICE.scene.x, OFFICE.scene.y, OFFICE.scene.z)
    state.player = cmd.GET_PLAYER_CHAR(0)
end

--- The LAW_3 cutscene (:LAWYER3_321 to :LAWYER3_1464).
---@param m missionContext
local function playOfficeCutscene(m)
    buildCutscene(OFFICE.cutscene, OFFICE.offset, OFFICE.cast)

    -- clear_area 1 / set_player_coordinates / set_player_heading: the player is
    -- taken to the office door, which is where the cutscene is staged.
    cmd.CLEAR_AREA(OFFICE.door.x, OFFICE.door.y, OFFICE.door.z,
        OFFICE.door.radius, 1)
    cmd.SET_PLAYER_COORDINATES(0, OFFICE.door.x, OFFICE.door.y, OFFICE.door.z)
    cmd.SET_PLAYER_HEADING(0, OFFICE.door.heading)

    playback.fade(1500, 1)                         -- do_fade 1 1500
    cmd.SWITCH_RUBBISH(0)                          -- switch_rubbish 0
    cmd.SWITCH_STREAMING(1)                        -- switch_streaming 1
    cutscene.start()                               -- start_cutscene

    sayLines(OFFICE.lines)
    cutscene.untilTime(OFFICE.clearLinesAt)
    cutscene.clearPrints()                         -- clear_prints
    cutscene.untilTime(OFFICE.fadeOutAt)
    playback.fade(1500, 0)                         -- do_fade 0 1500
    cutscene.clearPrints()                         -- clear_prints
    m:wait(1000)                                   -- wait 1000

    -- The cutscene's track, only when the player sat through it: after a skip
    -- the sound is all that is left, and the SCM plays it out.
    if not cutscene.skipped() and cmd.HAS_MISSION_AUDIO_LOADED(OFFICE.audio.slot) then
        cmd.PLAY_MISSION_AUDIO(OFFICE.audio.slot)
        m:waitUntil(function()
            return cmd.HAS_MISSION_AUDIO_FINISHED(OFFICE.audio.slot)
        end)
    end

    waitForFade(m)
end

--[[--------------------------------------------------------------------------
    The street outside the office
--------------------------------------------------------------------------]]

--- The lawyer's car pulls up, he is walked to it and driven off
--- (:LAWYER3_1464 to :LAWYER3_2463).
---@param m missionContext
local function theLawyerLeaves(m)
    cmd.SWITCH_RUBBISH(1)                          -- switch_rubbish 1
    cutscene.clear()                               -- clear_cutscene
    state.cutscene = false
    for _, char in ipairs(OFFICE.chars) do
        cmd.UNLOAD_SPECIAL_CHARACTER(char[1])       -- unload_special_character 1 / 2
    end
    for _, model in ipairs(OFFICE.models) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model[1])
    end

    -- The models the two jurors need, requested while the scene plays.
    for _, model in ipairs({ 16, 42, 175, 38, 213, 196, 27, 265, 135, 64 }) do
        cmd.REQUEST_MODEL(model)
    end
    cmd.LOAD_SPECIAL_CHARACTER(4, "SPANDXA")        -- load_special_character 4 'SPANDXA'

    waitForModels(m, { 16, 175, 38, 213, 196, 42 })
    waitForModels(m, { 27, 135, 64 })

    cmd.SET_AREA_VISIBLE(0)                        -- set_area_visible 0
    cmd.LOAD_SCENE(STREET.scene.x, STREET.scene.y, STREET.scene.z)
    cmd.LOAD_MISSION_AUDIO(STREET.audio.slot, STREET.audio.key)  -- load_mission_audio 'LAW3_24' as 1
    m:wait(0)                                      -- wait 0

    cmd.SWITCH_WIDESCREEN(1)                       -- switch_widescreen 1
    cmd.SET_PLAYER_CONTROL(0, 0)                   -- set_player_control ... False
    cmd.SET_CAMERA_IN_FRONT_OF_PLAYER()            -- set_camera_in_front_of_player
    playback.fade(1000, 1)                         -- do_fade 1 1000
    cmd.SET_FIXED_CAMERA_POSITION(STREET.cam1[1], STREET.cam1[2], STREET.cam1[3],
        0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(STREET.look1[1], STREET.look1[2], STREET.look1[3], 2)

    -- 0@ and 15@: the car and the driver inside it.
    cmd.CLEAR_AREA(STREET.car.x, STREET.car.y, STREET.car.z,
        STREET.car.clearRadius, 1)
    state.lawyerCar = cmd.CREATE_CAR(STREET.car.model,
        STREET.car.x, STREET.car.y, STREET.car.z)
    state.driver = cmd.CREATE_CHAR_INSIDE_CAR(state.lawyerCar, 4, STREET.driver.model)
    cmd.SET_CAR_HEADING(state.lawyerCar, STREET.car.heading)

    -- 1@: the lawyer on the pavement, waiting in anim 3.
    cmd.CLEAR_AREA(STREET.lawyer.x, STREET.lawyer.y, STREET.lawyer.z, 10.0, 1)
    state.lawyer = cmd.CREATE_CHAR(4, STREET.lawyer.model,
        STREET.lawyer.x, STREET.lawyer.y, STREET.lawyer.z)
    cmd.SET_CHAR_HEADING(state.lawyer, STREET.lawyer.heading)
    cmd.CLEAR_CHAR_THREAT_SEARCH(state.lawyer)
    cmd.SET_CHAR_WAIT_STATE(state.lawyer, STREET.lawyer.waitAnim, STREET.lawyer.waitMs)

    waitForFade(m)                                 -- if get_fading_status ... wait 0
    m:wait(1000)                                   -- wait 1000

    -- He walks to the kerb, and the car drives to him.
    if not dead(state.lawyer) then
        cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(state.lawyer,
            STREET.lawyer.walkX, STREET.lawyer.walkY)
    end
    if not wrecked(state.lawyerCar) then
        cmd.SET_CAR_CRUISE_SPEED(state.lawyerCar, STREET.car.cruise)
        cmd.SET_CAR_DRIVING_STYLE(state.lawyerCar, STREET.car.style)
        cmd.SET_CAR_FORWARD_SPEED(state.lawyerCar, STREET.car.forward)
        local x, y, z = cmd.GET_CHAR_COORDINATES(state.lawyer)
        cmd.CAR_GOTO_COORDINATES_ACCURATE(state.lawyerCar, x, y, z)
    end

    -- TIMERA = 0 / if TIMERA <= 3000: the three seconds while he walks, and the
    -- pickup his death leaves behind (3@).
    local started = m:now()
    while m:now() - started <= STREET.wait do
        m:wait(0)
        if cmd.IS_CHAR_DEAD(state.lawyer) and not state.lawyerDropped then
            local x, y, z = cmd.GET_DEAD_CHAR_PICKUP_COORDS(state.lawyer)
            state.pickupLawyer = cmd.CREATE_PICKUP(STREET.item.model,
                STREET.item.type, x, y, z + 0.5)
            state.lawyerDropped = true
        end
    end

    -- The driver gets out, and is friendly to anyone but the player.
    if not dead(state.driver) and not wrecked(state.lawyerCar) then
        cmd.SET_CHAR_OBJ_LEAVE_CAR(state.driver, state.lawyerCar)
        cmd.SET_CHAR_PERSONALITY(state.driver, STREET.driver.personality)
    end

    -- The second shot: the office door, and the line the lawyer says.
    cmd.SET_FIXED_CAMERA_POSITION(STREET.cam2[1], STREET.cam2[2], STREET.cam2[3],
        0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(STREET.look2[1], STREET.look2[2], STREET.look2[3], 2)
    cmd.PRINT_NOW(STREET.line, STREET.lineMs, STREET.lineStyle)

    -- TIMERA = 0 / if TIMERA <= 3000: the driver runs off while it is said.
    started = m:now()
    while m:now() - started <= STREET.wait do
        m:wait(0)
        if not dead(state.driver) and not wrecked(state.lawyerCar)
            and not cmd.IS_CHAR_IN_CAR(state.driver, state.lawyerCar) then
            cmd.SET_CHAR_OBJ_RUN_TO_COORD(state.driver,
                STREET.driver.runX, STREET.driver.runY)
        end
    end

    if cmd.HAS_MISSION_AUDIO_LOADED(STREET.audio.slot) then
        cmd.PLAY_MISSION_AUDIO(STREET.audio.slot)  -- play_mission_audio 1
    end

    -- add_sprite_blip_for_coord $2165 = create_marker 18 at $540 $541 $542.
    -- Once, and it stays until the mission is over, which is what the SCM did
    -- with it (the only remove_blip $2165 is the cleanup's).
    state.blipCoord = cmd.ADD_SPRITE_BLIP_FOR_COORD(STREET.marker.x,
        STREET.marker.y, STREET.marker.z, STREET.marker.sprite)

    cmd.SET_PLAYER_CONTROL(0, 1)                   -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                       -- switch_widescreen 0
    playback.restoreJumpcut()                      -- restore_camera_jumpcut
    cmd.SET_CAMERA_IN_FRONT_OF_PLAYER()            -- set_camera_in_front_of_player

    if not dead(state.driver) then
        cmd.MARK_CHAR_AS_NO_LONGER_NEEDED(state.driver)  -- mark_char_as_no_longer_needed 15@
    end
    state.driver = nil
    state.lawyer = nil
end

--[[--------------------------------------------------------------------------
    The two jurors, put in the world
--------------------------------------------------------------------------]]

--- The juror, his car, his friend and the second juror's car
--- (:LAWYER3_2463 to :LAWYER3_2975).
---@param m missionContext
local function prepareJurors(m)
    -- if not has_special_character_loaded 4 ... wait 0
    m:waitUntil(function() return cmd.HAS_SPECIAL_CHARACTER_LOADED(4) end)

    -- mark_model_as_no_longer_needed 196 / 64 / 27: the street scene's three
    -- models are handed back.
    for _, model in ipairs({ 196, 64, 27 }) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    end

    -- $2147: the juror, with his blip and his 300 health.
    cmd.CLEAR_AREA(JUROR1.x, JUROR1.y, JUROR1.z, 2.0, 1)
    state.juror1 = cmd.CREATE_CHAR(4, JUROR1.model, JUROR1.x, JUROR1.y, JUROR1.z)
    cmd.SET_CHAR_PERSONALITY(state.juror1, JUROR1.personality)
    cmd.SET_CHAR_ONLY_DAMAGED_BY_PLAYER(state.juror1, 1)
    state.blipJuror1 = cmd.ADD_BLIP_FOR_CHAR(state.juror1)   -- $2157
    cmd.SET_CHAR_HEALTH(state.juror1, JUROR1.health)
    cmd.SET_CHAR_HEADING(state.juror1, JUROR1.heading)
    cmd.CLEAR_CHAR_THREAT_SEARCH(state.juror1)
    cmd.SET_CHAR_RUNNING(state.juror1, 1)

    -- $2159: his car, locked, heavy, and with tyres that cannot be shot out.
    cmd.CLEAR_AREA(JUROR1.car.x, JUROR1.car.y, 10.2, JUROR1.car.clearRadius, 1)
    state.juror1Car = cmd.CREATE_CAR(JUROR1.car.model,
        JUROR1.car.x, JUROR1.car.y, JUROR1.car.z)
    cmd.SET_CAR_HEADING(state.juror1Car, JUROR1.car.heading)
    cmd.LOCK_CAR_DOORS(state.juror1Car, 3)
    cmd.SET_CAR_HEAVY(state.juror1Car, 1)
    cmd.SET_CAN_BURST_CAR_TYRES(state.juror1Car, 0)

    -- $2149: the friend.
    state.friend = cmd.CREATE_CHAR(4, JUROR1.friend.model,
        JUROR1.friend.x, JUROR1.friend.y, JUROR1.friend.z)
    cmd.SET_CHAR_PERSONALITY(state.friend, JUROR1.friend.personality)
    cmd.CLEAR_CHAR_THREAT_SEARCH(state.friend)

    -- $2166: the second juror's car, up in Vice Point, stopped and locked with
    -- a blip of its own above it.
    cmd.CLEAR_AREA(JUROR2.car.x, JUROR2.car.y, JUROR2.car.z,
        JUROR2.car.clearRadius, 1)
    state.juror2Car = cmd.CREATE_CAR(JUROR2.car.model,
        JUROR2.car.x, JUROR2.car.y, JUROR2.car.z)
    cmd.SET_CAR_HEADING(state.juror2Car, JUROR2.car.heading)
    cmd.LOCK_CAR_DOORS(state.juror2Car, 3)
    state.blipJuror2 = cmd.ADD_BLIP_FOR_CAR(state.juror2Car)  -- $2158
    cmd.SET_CAR_CRUISE_SPEED(state.juror2Car, JUROR2.car.cruise)
    cmd.SET_CAR_HEAVY(state.juror2Car, 1)

    cmd.PRINT_NOW(WORDS.jurors, WORDS.jurorsMs, WORDS.jurorsStyle)

    -- Four seconds of the street before anything is frozen: the player is meant
    -- to see them first.
    m:wait(WORDS.revealMs)

    if not wrecked(state.juror1Car) then
        cmd.FREEZE_CAR_POSITION(state.juror1Car, 1)
    end
    if not wrecked(state.juror2Car) then
        cmd.FREEZE_CAR_POSITION(state.juror2Car, 1)
    end
    if not dead(state.juror1) then
        cmd.FREEZE_CHAR_POSITION(state.juror1, 1)
    end
    if not dead(state.friend) then
        cmd.FREEZE_CHAR_POSITION(state.friend, 1)
    end

    cmd.PRINT_HELP(WORDS.help)                     -- print_help 'HELP23'
    cmd.FLASH_HUD_OBJECT(WORDS.hudIcon)            -- flash_hud_object 8
    m:wait(WORDS.hudFlashMs)
    cmd.FLASH_HUD_OBJECT(-1)                       -- flash_hud_object -1

    pickJurorLine()                                -- gosub @LAWYER3_8310
    state.helpAt = m:now()                         -- TIMERA = 0
end

--[[--------------------------------------------------------------------------
    The first juror's crash: :LAWYER3_3338 to :LAWYER3_4943
--------------------------------------------------------------------------]]

--- The SCM's "TIMERB = 0 / if TIMERB <= N ... wait 0 ... goto" window, with the
--- juror checked every frame the way the crash checks him.
---@param m missionContext
---@param ms integer
local function crashWindow(m, ms)
    local started = m:now()
    while m:now() - started <= ms do
        m:wait(0)
        checkJuror1(m)
    end
end

--- A car comes down the road and rams the juror's, his tyre goes, his boot
--- pops, and the two pickups fall out of the back of the ramming car.
---@param m missionContext
local function crashScene(m)
    local crash = JUROR1.crash
    local car = state.juror1Car

    -- The player's own car, if he is parked on top of the juror, is moved off
    -- first (set_car_coordinates $2156 at 201.9 -1020.8 9.4).
    if cmd.IS_PLAYER_IN_ANY_CAR(0) then
        local held = cmd.STORE_CAR_PLAYER_IS_IN(0)
        if not wrecked(held) and cmd.LOCATE_PLAYER_IN_CAR_3D(0,
            JUROR1.parkBox[1], JUROR1.parkBox[2], JUROR1.parkBox[3],
            JUROR1.parkBox[4], JUROR1.parkBox[5], JUROR1.parkBox[6], 0) then
            cmd.SET_CAR_COORDINATES(held, JUROR1.parkX, JUROR1.parkY, JUROR1.parkZ)
            cmd.SET_CAR_HEADING(held, JUROR1.parkHeading)
        end
    end

    if not wrecked(car) then
        cmd.SET_CAR_HEAVY(car, 0)                  -- set_car_heavy $2159 very_heavy 0
    end
    cmd.LOCK_CAR_DOORS(car, 7)
    cmd.SET_PLAYER_CONTROL(0, 0)                   -- set_player_control ... False
    cmd.SWITCH_WIDESCREEN(1)                       -- switch_widescreen 1
    cmd.SET_CAR_CRUISE_SPEED(car, 0.0)
    cmd.SET_FIXED_CAMERA_POSITION(crash.cam[1], crash.cam[2], crash.cam[3],
        0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(crash.look[1], crash.look[2], crash.look[3], 2)

    -- $2161 and 11@: the car that does it, and its driver.
    cmd.CLEAR_AREA(JUROR1.car.x, JUROR1.car.y, 10.2, 10.0, 1)
    cmd.CLEAR_AREA(crash.x, crash.y, crash.z, 10.0, 1)
    state.crashCar = cmd.CREATE_CAR(crash.model, crash.x, crash.y, crash.z)
    state.crashDriver = cmd.CREATE_CHAR_INSIDE_CAR(state.crashCar, 4,
        crash.driverModel)
    cmd.SET_CHAR_PERSONALITY(state.crashDriver, crash.driverPersonality)
    cmd.SET_CAR_HEADING(state.crashCar, crash.heading)
    cmd.SET_CAR_CRUISE_SPEED(state.crashCar, crash.cruise)
    cmd.SET_CAR_FORWARD_SPEED(state.crashCar, crash.forward)
    cmd.SET_CAR_DRIVING_STYLE(state.crashCar, crash.style)
    cmd.CAR_GOTO_COORDINATES(state.crashCar, crash.gotoX, crash.gotoY, crash.gotoZ)
    cmd.SET_CAR_HEAVY(state.crashCar, 1)

    -- And the juror's car drives into the junction to meet it.
    cmd.CLEAR_AREA(JUROR1.car.gotoX, JUROR1.car.gotoY, JUROR1.car.gotoZ, 10.0, 1)
    cmd.CAR_GOTO_COORDINATES(car, JUROR1.car.gotoX, JUROR1.car.gotoY,
        JUROR1.car.gotoZ)
    cmd.SET_CAR_CRUISE_SPEED(car, JUROR1.car.gotoSpeed)
    cmd.SET_CAR_DRIVING_STYLE(car, JUROR1.car.style)

    crashWindow(m, crash.wait1)

    -- The hit: one tyre, both boots, and the two cars stop where they are.
    if not wrecked(car) then
        cmd.SET_CAN_BURST_CAR_TYRES(car, 1)
        cmd.BURST_CAR_TYRE(car, 0)                 -- burst_car_tyre $2159 deflate_tire 0
        cmd.POP_CAR_BOOT_USING_PHYSICS(car)
        if not wrecked(state.crashCar) then
            cmd.POP_CAR_BOOT_USING_PHYSICS(state.crashCar)
        end
        cmd.CAR_SET_IDLE(car)                      -- car_set_idle $2159
        cmd.SET_CAR_CRUISE_SPEED(car, 0.0)
        if not wrecked(state.crashCar) then
            cmd.SET_CAR_CRUISE_SPEED(state.crashCar, 0.0)
        end
    end

    -- 12@ and 13@: the two pickups off the back of the ramming car, 250 and
    -- then 500 milliseconds in.
    crashWindow(m, crash.wait2)
    if not wrecked(state.crashCar) then
        local x, y, z = cmd.GET_OFFSET_FROM_CAR_IN_WORLD_COORDS(state.crashCar,
            crash.offset[1], crash.offset[2], crash.offset[3])
        state.pickupCar1 = cmd.CREATE_PICKUP(STREET.item.model,
            STREET.item.type, x, y, z)
    end

    crashWindow(m, crash.wait3)
    if not wrecked(state.crashCar) then
        local x, y, z = cmd.GET_OFFSET_FROM_CAR_IN_WORLD_COORDS(state.crashCar,
            crash.offset[1], crash.offset[2], crash.offset[3])
        state.pickupCar2 = cmd.CREATE_PICKUP(STREET.item.model,
            STREET.item.type, x, y, z)
    end

    crashWindow(m, crash.wait4)

    -- The bars come off and the player is told what to do with the juror:
    -- HELP40 the first time, and LAW3_9 on every time after that.
    cmd.SWITCH_WIDESCREEN(0)                       -- switch_widescreen 0
    cmd.SET_FIXED_CAMERA_POSITION(crash.afterCam[1], crash.afterCam[2],
        crash.afterCam[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(crash.afterLook[1], crash.afterLook[2],
        crash.afterLook[3], 2)

    if state.helpState == 0 then
        cmd.PRINT_HELP(WORDS.helpFollow)           -- print_help 'HELP40'
        state.helpAt = m:now()                     -- TIMERA = 0
        state.helpState = 1
    else
        cmd.PRINT_NOW(WORDS.scared, WORDS.scaredMs, 2)   -- print_now 'LAW3_9' 4000 2
    end

    -- :LAWYER3_4622: four seconds, or the cross button held down, which ends
    -- the window early.
    local started = m:now()
    while m:now() - started <= crash.wait5 do
        m:wait(0)
        checkJuror1(m)
        if cmd.IS_BUTTON_PRESSED(0, 16) then
            while cmd.IS_BUTTON_PRESSED(0, 16) do
                m:wait(0)
                if m:now() - started > crash.wait5 then
                    break
                end
                checkJuror1(m)
            end
            break
        end
    end

    -- :LAWYER3_4896: he is put back to full health, the ramming car is handed
    -- back, and the player is free again.
    if not dead(state.juror1) then
        cmd.SET_CHAR_HEALTH(state.juror1, JUROR1.health)
    end
    if not wrecked(state.crashCar) then
        cmd.SET_CAR_HEAVY(state.crashCar, 0)
    end
    cmd.SET_PLAYER_CONTROL(0, 1)                   -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                       -- switch_widescreen 0
    playback.restoreJumpcut()                      -- restore_camera_jumpcut
    cmd.PRINT_NOW(WORDS.scared, WORDS.scaredMsAgain, 2)
    state.juror1Bailed = true                      -- 9@ = 1
end

--[[--------------------------------------------------------------------------
    The first juror's scare: gosub @LAWYER3_8492
--------------------------------------------------------------------------]]

--- He is taken somewhere quiet, killed off the record, put back on his feet and
--- runs away: the scene that counts as the first juror scared ($2153 += 1).
--- Safe to call from anywhere in the loop, twice in one frame: the SCM's own
--- `if $2154 == 0` guard is the first line.
---@param m missionContext
local function scareJurorOne(m)
    if state.juror1Scared then
        return
    end
    if dead(state.juror1) then
        return
    end

    local juror = state.juror1

    playback.fade(SCARE.fadeMs, 0)                 -- do_fade 0 500
    cmd.SHUT_PLAYER_UP(0, 1)                       -- shut_player_up ... 1
    cmd.SET_PLAYER_CONTROL(0, 0)                   -- set_player_control ... False
    cmd.SWITCH_WIDESCREEN(1)                       -- switch_widescreen 1
    cmd.PLAYER_LOOK_AT_CHAR_ALWAYS(0, juror)       -- player_look_at_char_always
    markers.dropJuror1()                           -- remove_blip $2157
    cmd.SET_CHAR_OBJ_NO_OBJ(juror)                 -- set_char_obj_no_obj $2147

    if cmd.HAS_MISSION_AUDIO_LOADED(1) then
        cmd.PLAY_MISSION_AUDIO(1)                  -- play_mission_audio 1
    end
    cmd.LOAD_MISSION_AUDIO(SCARE.audio.slot, SCARE.audio.key)  -- load_mission_audio 'LAW3_22' as 2
    sayJurorLine()                                 -- print_now 'LAW3_x' time 3000 1

    waitForFade(m)                                 -- if get_fading_status ... wait 0

    -- The quiet corner he is taken to, and the player put down behind him.
    cmd.LOAD_SCENE(SCARE.scene.x, SCARE.scene.y, SCARE.scene.z)
    cmd.SET_FIXED_CAMERA_POSITION(SCARE.cam[1], SCARE.cam[2], SCARE.cam[3],
        0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(SCARE.look[1], SCARE.look[2], SCARE.look[3], 2)
    cmd.STOP_PLAYER_LOOKING(0)                     -- stop_player_looking
    cmd.CLEAR_AREA(SCARE.player.x, SCARE.player.y, SCARE.player.z, 1.0, 1)
    cmd.SET_PLAYER_COORDINATES(0, SCARE.player.x, SCARE.player.y, SCARE.player.z)

    -- delete_char $2147 / create_char $2147: he is the same juror, standing
    -- somewhere else, and the SCM gave the new one the old one's variable.
    cmd.DELETE_CHAR(juror)
    state.juror1 = nil
    cmd.CLEAR_AREA(SCARE.juror.x, SCARE.juror.y, SCARE.juror.z, 5.0, 1)
    state.juror1 = cmd.CREATE_CHAR(4, JUROR1.model,
        SCARE.juror.x, SCARE.juror.y, SCARE.juror.z)

    playback.fade(SCARE.fadeMs, 1)                 -- do_fade 1 500
    if not dead(state.juror1) then
        cmd.SET_CHAR_THREAT_SEARCH(state.juror1, 1)
        cmd.SET_CHAR_RUNNING(state.juror1, 1)
        cmd.SET_CHAR_OBJ_RUN_TO_COORD(state.juror1, SCARE.runX, SCARE.runY)
    end

    -- TIMERB = 0 / if TIMERB <= 5000: his line plays as soon as the juror's own
    -- has finished.
    local started = m:now()
    while m:now() - started <= SCARE.runMs do
        m:wait(0)
        if cmd.HAS_MISSION_AUDIO_FINISHED(1)
            and cmd.HAS_MISSION_AUDIO_LOADED(SCARE.audio.slot) then
            cmd.PLAY_MISSION_AUDIO(SCARE.audio.slot)
        end
    end

    -- The next juror says a different line.
    pickJurorLine()                                -- gosub @LAWYER3_8310
    cmd.SET_PLAYER_HEADING(0, SCARE.player.heading)
    cmd.SET_PLAYER_CONTROL(0, 1)                   -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                       -- switch_widescreen 0
    playback.restoreJumpcut()                      -- restore_camera_jumpcut
    cmd.SHUT_PLAYER_UP(0, 0)                       -- shut_player_up ... 0

    state.scared = state.scared + 1                -- $2153 += 1

    if not dead(state.juror1) then
        cmd.DELETE_CHAR(state.juror1)              -- delete_char $2147
    end
    state.juror1 = nil

    if not wrecked(state.juror1Car) then
        cmd.MARK_CAR_AS_NO_LONGER_NEEDED(state.juror1Car)
    end
    if not wrecked(state.crashCar) then
        cmd.MARK_CAR_AS_NO_LONGER_NEEDED(state.crashCar)
    end
    if not dead(state.crashDriver) then
        cmd.MARK_CHAR_AS_NO_LONGER_NEEDED(state.crashDriver)
    end
    state.crashDriver = nil

    if not wrecked(state.juror1Car) then
        cmd.LOCK_CAR_DOORS(state.juror1Car, 1)
    end

    state.juror1Scared = true                      -- $2154 = 1
end

--[[--------------------------------------------------------------------------
    The first juror: the three lines his car says as it goes
--------------------------------------------------------------------------]]

--- The SCM's "load_mission_audio 'X' as 2 / if not has_mission_audio_loaded 2
--- ... wait 0 ... goto" loop, with the two checks it makes every pass: the car
--- dying plays the scare scene from here, and the juror dying fails the
--- mission. (That second one is one of the SCM's own oddities: a juror taken
--- off the record by that scene reads as dead on the very next line and loses
--- the mission. It is kept as it is, and it is not reachable in practice - he
--- is out of the car before the car is wrecked.)
---@param m missionContext
---@param key string
local function playCarLine(m, key)
    cmd.LOAD_MISSION_AUDIO(CAR_LINE_SLOT, key)
    while not cmd.HAS_MISSION_AUDIO_LOADED(CAR_LINE_SLOT) do
        m:wait(0)
        if wrecked(state.juror1Car) then
            scareJurorOne(m)                       -- gosub @LAWYER3_8492
        end
        if dead(state.juror1) then
            jurorLost(m, "the juror is dead")
        elseif cmd.IS_CHAR_LEAVING_VEHICLE_TO_DIE(state.juror1) then
            jurorLost(m, "the juror is dying")
        end
    end
    cmd.PLAY_MISSION_AUDIO(CAR_LINE_SLOT)          -- play_mission_audio 2
end

--- :LAWYER3_5318 to :LAWYER3_6054: three lines, each once, as his car loses
--- health under him at 950, 850 and 750 ($2167 counts them).
---@param m missionContext
local function damageLines(m)
    local juror = state.juror1
    local car = state.juror1Car

    if dead(juror) or wrecked(car) or not cmd.IS_CHAR_IN_CAR(juror, car) then
        return
    end

    for step, line in ipairs(CAR_LINES) do
        if state.damageStep == step - 1
            and not cmd.IS_CAR_HEALTH_GREATER(car, line[1]) then
            playCarLine(m, line[2])
            state.damageStep = step
            return
        end
    end
end

--[[--------------------------------------------------------------------------
    The second juror's scare: :LAWYER3_7117 to :LAWYER3_8035
--------------------------------------------------------------------------]]

--- The second juror's car is done for, so the SCM takes the player to the man
--- himself: he says his line and runs off, and that is the second juror scared.
--- Safe to call twice: `$2155` is what the SCM tested before it played.
---@param m missionContext
local function scareJurorTwo(m)
    if state.juror2Scared then
        return
    end

    local player = state.player
    local car = state.juror2Car
    local scene = JUROR2

    playback.fade(scene.fadeMs, 0)                 -- do_fade 0 500
    cmd.LOAD_MISSION_AUDIO(scene.audio.slot, scene.audio.key)  -- load_mission_audio 'LAW3_20' as 2
    waitForFade(m)                                 -- if get_fading_status ... wait 0

    cmd.LOAD_SCENE(scene.scene.x, scene.scene.y, scene.scene.z)
    cmd.SET_PLAYER_CONTROL(0, 0)                   -- set_player_control ... False
    cmd.SWITCH_WIDESCREEN(1)                       -- switch_widescreen 1
    if not wrecked(car) then
        cmd.LOCK_CAR_DOORS(car, 1)                 -- lock_car_doors $2166 1
    end

    -- The player, on foot or out of his car, at the kerb.
    cmd.CLEAR_AREA(scene.player.x, scene.player.y, scene.player.z, 1.0, 1)
    if not cmd.IS_PLAYER_IN_ANY_CAR(0) then
        cmd.SET_PLAYER_COORDINATES(0, scene.player.x, scene.player.y, scene.player.z)
    else
        cmd.WARP_PLAYER_FROM_CAR_TO_COORD(0,
            scene.player.x, scene.player.y, scene.player.z)
    end

    -- The car is moved out of the way if it is standing where the juror walks.
    if not wrecked(car) and cmd.LOCATE_CAR_2D(car,
        scene.scene.x, scene.scene.y, scene.car.boxX, scene.car.boxY) then
        cmd.SET_CAR_COORDINATES(car, scene.car.parkX, scene.car.parkY, scene.car.parkZ)
    end

    cmd.SET_PLAYER_HEADING(0, scene.player.heading)

    -- $2148: the juror himself, and his car's blip comes off the map here.
    cmd.CLEAR_AREA(scene.x, scene.y, scene.z, 1.0, 1)
    state.juror2 = cmd.CREATE_CHAR(4, scene.model, scene.x, scene.y, scene.z)
    cmd.SET_CHAR_HEADING(state.juror2, scene.heading)
    markers.dropJuror2()                           -- remove_blip $2158

    cmd.SET_FIXED_CAMERA_POSITION(scene.cam1[1], scene.cam1[2], scene.cam1[3],
        0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(scene.look1[1], scene.look1[2], scene.look1[3], 2)
    cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(player, scene.x, scene.y)
    m:waitUntil(function()
        return cmd.HAS_MISSION_AUDIO_LOADED(scene.audio.slot)
    end)                                           -- 7529

    playback.fade(scene.fadeMs, 1)                 -- do_fade 1 500
    cmd.PLAY_MISSION_AUDIO(scene.audio.slot)       -- play_mission_audio 2
    cmd.PRINT_NOW(scene.text, scene.textMs, scene.textStyle)
    m:wait(scene.wait1)

    if cmd.HAS_MISSION_AUDIO_LOADED(1) then
        cmd.PLAY_MISSION_AUDIO(1)                  -- play_mission_audio 1
    end
    cmd.LOAD_MISSION_AUDIO(scene.audio.slot, scene.afterKey)  -- load_mission_audio 'LAW3_23' as 2
    sayJurorLine()                                 -- print_now 'LAW3_x' time 3000 1
    m:wait(scene.wait2)

    -- His own line plays out, and then he runs.
    m:waitUntil(function() return cmd.HAS_MISSION_AUDIO_FINISHED(1) end)  -- 7820
    if not dead(state.juror2) then
        cmd.SET_CHAR_OBJ_RUN_TO_COORD(state.juror2, scene.runX, scene.runY)
    end
    if cmd.HAS_MISSION_AUDIO_LOADED(scene.audio.slot) then
        cmd.PLAY_MISSION_AUDIO(scene.audio.slot)  -- play_mission_audio 2
    end

    cmd.SET_FIXED_CAMERA_POSITION(scene.cam2[1], scene.cam2[2], scene.cam2[3],
        0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(scene.look2[1], scene.look2[2], scene.look2[3], 2)
    m:wait(scene.wait3)

    cmd.SET_PLAYER_CONTROL(0, 1)                   -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                       -- switch_widescreen 0
    playback.restoreJumpcut()                      -- restore_camera_jumpcut
    cmd.SET_CAMERA_BEHIND_PLAYER()                 -- set_camera_behind_player
    cmd.SET_CHAR_OBJ_NO_OBJ(player)                -- set_char_obj_no_obj $player_actor
    if not dead(state.juror2) then
        cmd.DELETE_CHAR(state.juror2)              -- delete_char $2148
    end
    state.juror2 = nil
    if not wrecked(car) then
        cmd.MARK_CAR_AS_NO_LONGER_NEEDED(car)      -- mark_car_as_no_longer_needed $2166
    end

    pickJurorLine()                                -- gosub @LAWYER3_8310
    if not wrecked(car) then
        cmd.SET_CAR_HEAVY(car, 0)                  -- set_car_heavy $2166 very_heavy 0
    end

    state.scared = state.scared + 1                -- $2153 += 1
    state.juror2Scared = true                      -- $2155 = 1
end

--[[--------------------------------------------------------------------------
    The loop: :LAWYER3_2975 to :LAWYER3_8042
--------------------------------------------------------------------------]]

--- HAS_CHAR_BEEN_DAMAGED_BY_WEAPON for each of the three melee weapons the SCM
--- counts (`hit_by_weapon 46`, `40`, `39`, as one `if or`).
---@param juror integer
---@return boolean
local function damagedByMelee(juror)
    for _, weapon in ipairs(MELEE_WEAPONS) do
        if cmd.HAS_CHAR_BEEN_DAMAGED_BY_WEAPON(juror, weapon) then
            return true
        end
    end
    return false
end

--- The mission's main loop: everything that can happen to either juror, in the
--- order the SCM asked about them each frame, until two of them are scared.
---@param m missionContext
local function huntTheJurors(m)
    local car = state.juror1Car             -- $2159
    local friend = state.friend             -- $2149
    local other = state.juror2Car           -- $2166

    while state.scared < JURORS_TO_SCARE do
        m:wait(0)                           -- wait 0

        -- $2154 == 0: while the first juror has not been scared, losing him -
        -- dead, or dying on his way out of the car - is the mission lost.
        if not state.juror1Scared and state.juror1 ~= nil then
            if cmd.IS_CHAR_DEAD(state.juror1) then
                jurorLost(m, "the juror is dead")
            elseif cmd.IS_CHAR_LEAVING_VEHICLE_TO_DIE(state.juror1) then
                jurorLost(m, "the juror is dying")
            end
        end

        -- :LAWYER3_3098. The first juror, and his car, while the car is still
        -- a car.
        if not wrecked(car) then
            -- 14@ == 0: the first time the player comes within 30 metres the
            -- three of them come off their freeze.
            if not state.woken
                and cmd.LOCATE_PLAYER_ANY_MEANS_CAR_2D(0, car,
                    JUROR1.wakeRadius, JUROR1.wakeRadius, 0) then
                cmd.FREEZE_CAR_POSITION(car, 0)             -- in_current_position False
                if not dead(state.juror1) then
                    cmd.FREEZE_CHAR_POSITION(state.juror1, 0)
                end
                if not dead(friend) then
                    cmd.FREEZE_CHAR_POSITION(friend, 0)
                end
                state.woken = true                          -- 14@ = 1
            end

            -- :LAWYER3_3239 to _3338: a car wrecked past 700 and he gets out of
            -- it, which is the first half of his scare.
            if not dead(state.juror1) and not wrecked(car)
                and cmd.IS_CHAR_IN_CAR(state.juror1, car) then
                if not cmd.IS_CAR_HEALTH_GREATER(car, JUROR1.carWakeHealth) then
                    cmd.SET_CHAR_OBJ_LEAVE_CAR(state.juror1, car)
                    cmd.LOCK_CAR_DOORS(car, 1)
                    state.juror1Bailed = true               -- 9@ = 1
                    state.juror1ToldToGetIn = true          -- $2151 = 1
                end

                -- and the crash itself, once
                if not state.juror1Bailed and not state.juror1Scared then
                    crashScene(m)
                end
            end
        end

        -- :LAWYER3_4978. A wrecked car ends him wherever he is.
        if wrecked(car) then
            scareJurorOne(m)                                -- gosub @LAWYER3_8492
        else
            -- :LAWYER3_5008: shooting at him, hurting him or aiming at him sends
            -- him for his car, and his friend runs off ($2162 once).
            local juror = state.juror1
            if juror ~= nil and not cmd.IS_CHAR_DEAD(juror)
                and not state.juror1EnteredCar
                and cmd.LOCATE_PLAYER_ANY_MEANS_CAR_2D(0, car,
                    JUROR1.nearRadius, JUROR1.nearRadius, 0) then
                if cmd.IS_PLAYER_SHOOTING(0)
                    or not cmd.IS_CHAR_HEALTH_GREATER(juror, JUROR1.healthAfterHit)
                    or cmd.IS_PLAYER_TARGETTING_CHAR(0, juror) then
                    if not wrecked(car) then
                        if not cmd.IS_CHAR_DEAD(juror) then
                            cmd.SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER(juror, car)
                            cmd.SET_CHAR_ONLY_DAMAGED_BY_PLAYER(juror, 1)
                            cmd.SET_CHAR_HEALTH(juror, JUROR1.health)
                        end
                        if not dead(friend) then
                            cmd.SET_CHAR_OBJ_RUN_TO_COORD(friend,
                                JUROR1.friend.runX, JUROR1.friend.runY)
                            state.friendFled = true         -- 10@ = 1
                        end
                    end
                    state.juror1EnteredCar = true           -- $2162 = 1
                end
            end

            -- :LAWYER3_5221: his car, back where it started and wrecked past
            -- 600, is the same scare as the crash over the road.
            if not cmd.LOCATE_CAR_3D(car, JUROR1.car.x, JUROR1.car.y, JUROR1.car.z,
                JUROR1.car.homeBox, JUROR1.car.homeBox, JUROR1.car.homeBox)
                and not cmd.IS_CAR_HEALTH_GREATER(car, JUROR1.carHomeHealth)
                and not dead(state.juror1) then
                state.juror1Bailed = true
                state.juror1ToldToGetIn = true
            end

            -- :LAWYER3_5318: the three lines the car says as it goes.
            if not state.juror1Scared then
                damageLines(m)
            end
        end

        -- :LAWYER3_6065: the friend, once the player has leaned on him.
        if not dead(friend) then
            if not state.friendFled then
                if not cmd.IS_CHAR_HEALTH_GREATER(friend, 99)
                    or state.juror1Hits[1] then
                    cmd.SET_CHAR_OBJ_RUN_TO_COORD(friend,
                        JUROR1.friend.runX, JUROR1.friend.runY)
                    if not dead(state.juror1) then
                        cmd.SET_CHAR_ONLY_DAMAGED_BY_PLAYER(state.juror1, 1)
                        cmd.SET_CHAR_HEALTH(state.juror1, JUROR1.health)
                    end
                    state.friendFled = true                 -- 10@ = 1
                end
            end
        else
            state.friendFled = true                         -- 10@ = 1
        end

        -- :LAWYER3_6191: everything that only happens while the first juror is
        -- still standing.
        if not dead(state.juror1) then
            local juror = state.juror1

            -- The two of them turn to each other and talk, once, with the
            -- player within 50 metres (8@).
            if not dead(friend) and not state.chatting
                and cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_2D(0, juror, 50.0, 50.0, 0) then
                cmd.TURN_CHAR_TO_FACE_CHAR(juror, friend)
                cmd.TURN_CHAR_TO_FACE_CHAR(friend, juror)
                cmd.SET_CHARS_CHATTING(juror, friend, 999999999)
                cmd.SET_CHARS_CHATTING(friend, juror, 999999999)
                state.chatting = true                       -- 8@ = 1
            end

            -- (10@ == 1, 5@ == 0, $2150 == 0): the friend has gone and the first
            -- hit has landed, so he goes for his car.
            if state.friendFled and not state.juror1Hits[1]
                and not state.toldToGetIn then
                cmd.CLEAR_CHAR_LAST_WEAPON_DAMAGE(juror)
                if not wrecked(car) then
                    cmd.SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER(juror, car)
                end
                state.toldToGetIn = true                    -- $2150 = 1
            end

            -- :LAWYER3_6411 / _6530 / _6649: three hits with one of the melee
            -- weapons, each counted once (5@, 6@, 7@ into $2163). The SCM wrote
            -- the same test three times and cleared the damage after each hit,
            -- so no more than one of them can fire in a frame.
            for hit = 1, MELEE_HITS_TO_SCARE do
                if not state.juror1Hits[hit] and damagedByMelee(juror) then
                    state.hitCount = state.hitCount + 1         -- $2163 += 1
                    cmd.CLEAR_CHAR_LAST_WEAPON_DAMAGE(juror)
                    if not state.juror1ToldToGetIn and not wrecked(car) then
                        cmd.SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER(juror, car)
                    end
                    cmd.SET_CHAR_HEALTH(juror, JUROR1.health)
                    state.juror1Hits[hit] = true
                end
            end

            -- :LAWYER3_6768 / _6793: three hits, or the scare he already had
            -- and an open door.
            if state.hitCount == MELEE_HITS_TO_SCARE then
                scareJurorOne(m)
            end
            if state.juror1Bailed and not dead(state.juror1) and not wrecked(car)
                and not cmd.IS_CHAR_IN_CAR(state.juror1, car) then
                scareJurorOne(m)
            end
        end

        -- :LAWYER3_6869: five seconds after HELP40 the SCM swaps in HELP53.
        if state.helpState == 1 and m:now() - state.helpAt > WORDS.helpLaterMs then
            cmd.PRINT_HELP(WORDS.helpLater)
            state.helpState = 2
        end

        -- :LAWYER3_6923: the second juror's car, up in Vice Point.
        if wrecked(other) then
            scareJurorTwo(m)
        else
            -- _6946: the first time the player comes near, the car comes off
            -- its freeze and the SCM says what to do with it.
            if not state.juror2Noticed
                and cmd.LOCATE_PLAYER_ANY_MEANS_CAR_2D(0, other,
                    JUROR2.nearRadius, JUROR2.nearRadius, 0) then
                cmd.PRINT_NOW(JUROR2.audio.key, JUROR2.nearMs, WORDS.jurorsStyle)
                cmd.FREEZE_CAR_POSITION(other, 0)            -- in_current_position False
                if state.helpState == 0 then
                    cmd.PRINT_HELP(WORDS.helpFollow)
                    state.helpAt = m:now()                   -- TIMERA = 0
                    state.helpState = 1
                end
                state.juror2Noticed = true                   -- 2@ = 1
            end

            -- _7098: wrecked past 600 is enough for him, dead or not.
            if not cmd.IS_CAR_HEALTH_GREATER(other, JUROR2.car.health) then
                scareJurorTwo(m)
            end
        end
    end
end

--[[--------------------------------------------------------------------------
    The pass: :LAWYER3_8066
--------------------------------------------------------------------------]]

--- The world the SCM left behind for the next mission, and the pass itself.
---@param m missionContext
local function passTheMission(m)
    cmd.CLEAR_WANTED_LEVEL(0)                      -- clear_wanted_level $player_char
    cmd.PLAYER_MADE_PROGRESS(1)                    -- player_made_progress 1

    -- start_new_script @LAW4 and $867 = 1 are the story's: core/campaign.lua
    -- offers LAWYER4 once this is passed, and a mission must not start another
    -- one from its own teardown. $passed_LAW3_Jury_Fury = 1 and
    -- register_mission_passed 'LAW_3' are the save's, which core/mission.lua
    -- records from this id; the tune, the 'M_PASS' with 400 on it and the 400
    -- itself are what `money` below is for.
    m:passed()
end

--[[--------------------------------------------------------------------------
    The way back out

    The SCM's death-arrest cleanup (:LAWYER3_8139) and the restore every exit
    needs: the player's control, the bars, the camera, the blips, streaming, the
    audio, the weather, the pickups and the models. It is safe to run twice, so
    the framework can run it for a body that failed part-way after the body's
    own path already ran it.
--------------------------------------------------------------------------]]

local function restoreWorld()
    markers.dropAll()                              -- remove_blip $2157 $2158 $2165

    if state.cutscene then
        cutscene.clear()                           -- clear_cutscene
        state.cutscene = false
    end

    -- The player gets his game back whatever happened.
    cmd.SET_PLAYER_CONTROL(0, 1)                   -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                       -- switch_widescreen 0
    cmd.STOP_PLAYER_LOOKING(0)                     -- stop_player_looking
    playback.restoreJumpcut()                      -- restore_camera_jumpcut
    cmd.SHUT_PLAYER_UP(0, 0)                       -- shut_player_up ... 0
    cmd.SET_AREA_VISIBLE(0)                        -- set_area_visible 0

    cmd.SWITCH_RUBBISH(1)                          -- switch_rubbish 1
    cmd.SWITCH_STREAMING(1)                        -- switch_streaming 1
    cmd.SWITCH_WORLD_PROCESSING(1)                 -- switch_world_processing 1
    cmd.RELEASE_WEATHER()                          -- release_weather

    cmd.CLEAR_MISSION_AUDIO(1)                     -- clear_mission_audio 1
    cmd.CLEAR_MISSION_AUDIO(2)                     -- clear_mission_audio 2

    -- remove_pickup 3@ / 12@ / 13@
    for _, field in ipairs({ "pickupLawyer", "pickupCar1", "pickupCar2" }) do
        if state[field] ~= nil then
            cmd.REMOVE_PICKUP(state[field])
            state[field] = nil
        end
    end

    -- unload_special_character 4, and the office's two for a failure that never
    -- reached the street.
    cmd.UNLOAD_SPECIAL_CHARACTER(4)
    for slot = 1, #OFFICE.chars do
        cmd.UNLOAD_SPECIAL_CHARACTER(slot)
    end

    -- mark_model_as_no_longer_needed, the SCM's own list and the four office
    -- models.
    for _, model in ipairs({ 16, 175, 38, 213, 196, 42, 265, 27, 135, 64,
                             295, 296, 297, 298 }) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    end

    -- The two jurors' cars go back the way the SCM's cleanup left them, and all
    -- three are handed back.
    if not wrecked(state.juror1Car) then
        cmd.SET_CAR_HEAVY(state.juror1Car, 0)
        cmd.SET_CAN_BURST_CAR_TYRES(state.juror1Car, 1)
    end
    if not wrecked(state.juror2Car) then
        cmd.SET_CAR_HEAVY(state.juror2Car, 0)
    end
    for _, field in ipairs({ "lawyerCar", "juror1Car", "juror2Car" }) do
        if state[field] ~= nil then
            cmd.MARK_CAR_AS_NO_LONGER_NEEDED(state[field])
        end
    end

    resetState()
end

--[[--------------------------------------------------------------------------
    The mission
--------------------------------------------------------------------------]]

---@param m missionContext
local function body(m)
    prepareOffice(m)
    playOfficeCutscene(m)
    theLawyerLeaves(m)
    prepareJurors(m)
    huntTheJurors(m)
    passTheMission(m)
end

local jury_fury = {}

--- The mission, as core/mission.lua runs it. The id is the SCM's own script
--- name, so a save says the same thing it always did; the money is the SCM's
--- print_with_number_big 'M_PASS' number 400 / add_score money += 400.
local def = {
    id = "LAWYER3",
    title = "Jury Fury",
    money = 400,
    body = body,
    cleanup = restoreWorld,
}

--- Starts the mission. A story calls this from its own thread and the mission
--- runs in it; from the console (`lua run ...start()`) there is no script
--- thread to wait in, so it is given one, the way script.startMission gives a
--- file one.
function jury_fury.start()
    local co, isMain = coroutine.running()
    if co ~= nil and not isMain then
        mission.run(def)
        return
    end
    scheduler.start(function()
        mission.run(def)
    end, "lua:story/vice/missions/jury_fury", true, true)
end

return jury_fury
