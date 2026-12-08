-- An Old Friend: the opening mission, where Tommy delivers the money and ends
-- up with a lawyer and a hotel room. What is left of it is the hotel: the
-- cutscene in the room, where the next mission is agreed.
--
-- This is the :HOTEL block of main.scm (data/main.txt, line 31120), written out
-- top to bottom. Every step has the SCM line it used to be next to it, so the
-- two can be read side by side.
--
--   local an_old_friend = require("story.vice.missions.an_old_friend")
--   an_old_friend.start()
--
-- starts it on its own, without a story; from a story, `start()` runs the
-- mission in the caller's thread instead. A story that has it in its programme
-- starts it from there, e.g. story/vice/main.lua:
--
--   vice:mission{ id = "HOTEL", contact = { ... }, start = an_old_friend.start }

local mission = require("core.mission")
local cutscene = require("core.cutscene")

-- The room the cutscene is filmed in: upstairs at the hotel on Ocean Beach,
-- and the two room models that are hidden once it is over.
local OFFICE_X, OFFICE_Y, OFFICE_Z = 231.4, -1277.7, 19.0
local OFFICE_ROOM = -88          -- #MOB_MOBROOM2, by its object-table slot
local OFFICE_DETAILS = -89       -- #MOB_DETAILSB
local OFFICE_RADIUS = 50.0

-- Where the player stands when the cutscene ends: the hotel lobby, by the
-- door, which is the floor under the room.
local STREET_X, STREET_Y, STREET_Z = 223.1, -1276.7, 11.0
local STREET_HEADING = 258.0

local CUTSCENE_NAME = "INT_B"

-- The cutscene's cast, in the order the SCM created it. 109 and 110 are the two
-- special characters (CSPLAY is the player in his cutscene clothes); 295..298
-- are LOAD_SPECIAL_MODEL slots, and every one of them is named again by the
-- animation it plays.
local CAST = {
    { model = 109, anim = "CSPLAY" },   -- Tommy
    { model = 110, anim = "CSSONNY" },  -- Sonny
    { model = 295, anim = "PLYPHON" },  -- the phone in his hand
    { model = 296, anim = "COLPHON" },  -- the phone on the table
    { model = 297, anim = "MBTBFUL" },  -- the office furniture
    { model = 298, anim = "SCHAIR" },   -- and the chair
}

-- What has to be in memory before the cutscene can be built: the two
-- characters out of the special-character slots, and the four models the
-- office is dressed with. The slot number is what LOAD_SPECIAL_MODEL fills and
-- what the opcodes that wait for and release it take.
local SPECIAL_CHARS = {
    { slot = 1, name = "CSPLAY" },
    { slot = 2, name = "CSSONNY" },
}
local SPECIAL_MODELS = {
    { slot = 295, name = "PLYPHON" },
    { slot = 296, name = "COLPHON" },
    { slot = 297, name = "MBTBFUL" },
    { slot = 298, name = "SCHAIR" },
}

-- The lines, each at the millisecond of the cutscene's clock the SCM waited
-- for: INTB_B at 6133, INTB_A at 7184, and so on to INTB_U at 75104. The keys
-- are the cutscene's dialogue and its sound is the cutscene's own track, so a
-- line is only a subtitle, not mission audio.
local LINES = {
    { 6133, "INTB_B" },
    { 7184, "INTB_A" },
    { 13174, "INTB_C" },
    { 15932, "INTB_D" },
    { 19096, "INTB_E" },
    { 20800, "INTB_F" },
    { 23076, "INTB_G" },
    { 25352, "INTB_H" },
    { 29045, "INTB_I" },
    { 32884, "INTB_J" },
    { 36816, "INTB_K" },
    { 39960, "INTB_L" },
    { 46333, "INTB_M" },
    { 49904, "INTB_N" },
    { 51480, "INTB_O" },
    { 54960, "INTB_P" },
    { 56800, "INTB_Q" },
    { 61668, "INTB_R" },
    { 64584, "INTB_S" },
    { 69612, "INTB_T" },
    { 72104, "INTB_U" },
}

-- The clock reads of the SCM's last two waits: the last line clears at 75104,
-- and the fade out begins at 77104.
local CLEAR_LINES_AT = 75104
local FADE_OUT_AT = 77104

--- Sets the office up: the text, the lighting, the player held still and out
--- of sight, and the two room models switched on.
local function prepare(m)
    cmd.SCRIPT_NAME("HOTEL")                 -- script_name 'HOTEL'
    m:wait(0)
    cmd.LOAD_MISSION_TEXT("HOTEL")           -- load_mission_text 'HOTEL'
    cmd.SET_EXTRA_COLOURS(16, 0)             -- set_extra_colours 16 fade 0
    cmd.SET_EVERYONE_IGNORE_PLAYER(0, 1)     -- set_everyone_ignore_player ... 1
    cmd.SET_PLAYER_CONTROL(0, 0)             -- set_player_control ... False
    cmd.SET_PLAYER_VISIBLE(0, 0)             -- set_player_visible ... 0
    cmd.SWITCH_STREAMING(0)                  -- switch_streaming 0
    cmd.SWITCH_RUBBISH(0)                    -- switch_rubbish 0
    cmd.SET_AREA_VISIBLE(1)                  -- set_area_visible 1
    cmd.SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE(OFFICE_X, OFFICE_Y, OFFICE_Z,
        OFFICE_RADIUS, OFFICE_ROOM, 1)
    cmd.SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE(OFFICE_X, OFFICE_Y, OFFICE_Z,
        OFFICE_RADIUS, OFFICE_DETAILS, 1)
end

--- Requests the cast and the office, and waits until the streaming has them.
local function loadOffice(m)
    for _, char in ipairs(SPECIAL_CHARS) do
        cmd.LOAD_SPECIAL_CHARACTER(char.slot, char.name)
    end
    for _, model in ipairs(SPECIAL_MODELS) do
        cmd.LOAD_SPECIAL_MODEL(model.slot, model.name)
    end
    cmd.LOAD_ALL_MODELS_NOW()                -- load_all_models_now
    cmd.LOAD_SCENE(OFFICE_X, OFFICE_Y, OFFICE_Z)

    -- the SCM's "if or not has_special_character_loaded ... wait 0" loop
    while true do
        local ready = true
        for _, char in ipairs(SPECIAL_CHARS) do
            ready = ready and cmd.HAS_SPECIAL_CHARACTER_LOADED(char.slot)
        end
        for _, model in ipairs(SPECIAL_MODELS) do
            ready = ready and cmd.HAS_MODEL_LOADED(model.slot)
        end
        if ready then
            return
        end
        m:wait(0)
    end
end

-- Whether the cutscene is still up, so a mission that fails part-way can take
-- it down; the normal path clears it in tidyOffice.
local cutsceneUp = false

--- Builds the cutscene and starts it, from the office's own coordinates.
local function playCutscene()
    cutscene.load(CUTSCENE_NAME)             -- load_cutscene 'INT_B'
    cutscene.offset(231.411, -1277.707, 19.069)
    cutscene.nearClip(0.1)                   -- set_near_clip 0.1
    for _, member in ipairs(CAST) do
        cutscene.object(member.model, member.anim)
    end
    playback.fade(1500, 1)                   -- do_fade 1 1500
    cmd.SWITCH_RUBBISH(0)                    -- switch_rubbish 0
    cmd.SWITCH_STREAMING(1)                  -- switch_streaming 1
    cutscene.start()                         -- start_cutscene
    cutsceneUp = true
end

--- Says every line at its mark, then empties them and begins the fade out.
local function playDialogue()
    for _, line in ipairs(LINES) do
        cutscene.untilTime(line[1])
        cutscene.say(line[2])
    end
    cutscene.untilTime(CLEAR_LINES_AT)
    cutscene.clearPrints()                   -- clear_prints
    cutscene.untilTime(FADE_OUT_AT)
    playback.fade(1500, 0)                   -- do_fade 0 1500
    cutscene.clearPrints()                   -- clear_prints
    while playback.fading() do               -- if get_fading_status ... wait 0
        wait(0)
    end
end

--- Puts the office away, so the room is back to its everyday self.
local function tidyOffice()
    cmd.SWITCH_RUBBISH(1)                    -- switch_rubbish 1
    cutscene.clear()                         -- clear_cutscene
    cutsceneUp = false
    cmd.LOAD_SCENE(237.8, -1279.9, 10.0)
    cmd.PLAYER_MADE_PROGRESS(1)              -- player_made_progress 1
    for _, char in ipairs(SPECIAL_CHARS) do
        cmd.UNLOAD_SPECIAL_CHARACTER(char.slot) -- unload_special_character
    end
    for _, model in ipairs(SPECIAL_MODELS) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model.slot)
    end
    cmd.SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE(OFFICE_X, OFFICE_Y, OFFICE_Z,
        OFFICE_RADIUS, OFFICE_ROOM, 0)
    cmd.SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE(OFFICE_X, OFFICE_Y, OFFICE_Z,
        OFFICE_RADIUS, OFFICE_DETAILS, 0)

    -- The radar work the SCM did at this point belongs to the story, and it
    -- happens without the mission: the two REMOVE_BLIPs took away the blips the
    -- drive to the office put up, which this mission never adds, and the
    -- ADD_SPRITE_BLIP_FOR_CONTACT_POINT at $456, $457, $458 was the lawyer's
    -- contact point. core/campaign.lua puts that point up because HOTEL is
    -- passed, and `start_new_script @LAW1` (after the
    -- terminate_all_scripts_with_this_name 'LAW1' before it) is the watcher
    -- thread the story keeps for it.
    --
    -- A mission must not start the next one from its own teardown: the
    -- framework refuses a second mission while this one is finishing, so the
    -- hand-over is the story's job and there is nothing to write here.
end

--- Gives the game back what the mission took. Safe to run twice: the body runs
--- it on the way out and the mission framework runs it again when the body
--- failed part-way and never reached its own restore.
local function restoreWorld()
    if cutsceneUp then
        cutscene.clear()
        cutsceneUp = false
    end
    cmd.SET_PLAYER_CONTROL(0, 1)             -- set_player_control ... True
    cmd.SET_PLAYER_VISIBLE(0, 1)             -- set_player_visible ... 1
    cmd.SET_EVERYONE_IGNORE_PLAYER(0, 0)     -- set_everyone_ignore_player ... 0
    cmd.SWITCH_STREAMING(1)                  -- switch_streaming 1
    cmd.SWITCH_RUBBISH(1)                    -- switch_rubbish 1
    cmd.RELEASE_WEATHER()                    -- release_weather
    cmd.CLEAR_EXTRA_COLOURS(0)               -- clear_extra_colours 0
end

--- The story's clock and weather for the morning after the cutscene, and the
--- player put back on their feet, the last thing the block does.
local function leaveTheOffice(m)
    -- set_time_of_day 8 0: the night is over, and it is morning outside
    cmd.SET_TIME_OF_DAY(8, 0)
    cmd.FORCE_WEATHER_NOW(0)                 -- force_weather_now 0
    cmd.SET_PLAYER_CONTROL(0, 0)             -- set_player_control ... False
    m:wait(1000)
    playback.fade(1500, 1)                   -- do_fade 1 1500
    cmd.SET_PLAYER_COORDINATES(0, STREET_X, STREET_Y, STREET_Z)
    cmd.SET_PLAYER_HEADING(0, STREET_HEADING)
    playback.restoreJumpcut()                -- restore_camera_jumpcut
    cmd.SET_CAMERA_BEHIND_PLAYER()           -- set_camera_behind_player
    -- the phone was a cutscene object, not the player's: set_char_obj_no_obj
    cmd.SET_CHAR_OBJ_NO_OBJ(cmd.GET_PLAYER_CHAR(0))

    -- what the byte code left to the next mission and to the story script: the
    -- player gets control back, the world stops being ignored by everyone, and
    -- streaming carries on. MISSION_HAS_FINISHED does some of this as well, but
    -- a mission that can be started alone has to leave the game playable.
    restoreWorld()

    -- $222 = 1 said "the lawyer mission is available". The story says the same
    -- thing with `requires = "HOTEL"`: the pass mission.run records here is what
    -- offers the next mission, so no flag is set from this teardown.
end

local function body(m)
    prepare(m)
    loadOffice(m)
    playCutscene()
    playDialogue()
    tidyOffice()
    leaveTheOffice(m)
    -- the original block ends here and the story moves on: no pass screen, no
    -- tune, no money, only the completed HOTEL in the save that offers the
    -- lawyer's mission
    m:finished()
end

local an_old_friend = {}

--- The mission, as core/mission.lua runs it. The id is the SCM's own script
--- name, so a save says the same thing it always did.
local def = {
    id = "HOTEL",
    title = "An Old Friend",
    body = body,
    cleanup = restoreWorld,
}

--- Starts the mission. A story calls this from its own thread and the mission
--- runs in it; from the console (`lua run ...start()`) there is no script
--- thread to wait in, so it is given one, the way script.startMission gives a
--- file one.
function an_old_friend.start()
    local co, isMain = coroutine.running()
    if co ~= nil and not isMain then
        mission.run(def)
        return
    end
    scheduler.start(function()
        mission.run(def)
    end, "lua:story/vice/missions/an_old_friend", true, true)
end

return an_old_friend
