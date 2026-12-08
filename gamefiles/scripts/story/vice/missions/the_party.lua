-- The Party: mission 3 of the Vice City story, main.scm's :LAWYER1 block
-- (data/main.txt line 31477), written out top to bottom. Every step keeps the
-- SCM line it came from next to it, so the two can be read side by side.
--
--   local the_party = require("story.vice.missions.the_party")
--   the_party.start()
--
-- starts it on its own; from a story, `start()` runs the mission in the
-- caller's thread instead. story/vice/main.lua has it in its programme:
--
--   vice:mission{ id = "LAWYER1", requires = "HOTEL", ..., start = the_party.start }
--
-- The mission is three places and two cutscenes:
--
--   * Ken's office, the LAW_1A cutscene. It ends with the player back at the
--     office door, on his own - the SCM only clears the cutscene, points him at
--     the clothes shop and gives him back the world. There is no car here and
--     nothing to get into.
--   * The clothes shop up the road: the suit marker, then the scene where
--     Ken's car pulls up with its driver (13@, a character - NOT the player).
--     The player is put on foot at the shop door by the SET_PLAYER_COORDINATES
--     at :LAWYER1_2520, which the fade covers, and the SCM never gives him an
--     enter-car objective: the only SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER in the
--     block is aimed at the driver, later, in the docks phase. The old
--     converted script played the door-opening animation on the player; that
--     was the driver's objective applied to the wrong handle.
--   * Vice Port: the party on the yacht set (the LAW_1B cutscene with Diaz and
--     Mercedes), then the drive to the Pole Position club and the drop-off.
--
-- The two markers the old conversion flickered were the suit marker (the SCM's
-- ADD_SPRITE_BLIP_FOR_COORD, sprite 28, at $99..$101) and the docks checkpoint
-- (ADD_BLIP_FOR_COORD at $2113..$2115). Both ask for the radar icon AND the
-- marker in the world, and each is created once here - `state.marker` - and
-- removed before the next one goes up. No wait loop in this file adds a blip.
--
-- Everything the SCM did that this build has no Lua route for is called out in
-- a comment where it used to be, and the mission stays playable without it:
--   * `switch_car_generator $1949 cars_to_generate_to 0` (:LAWYER1_2082 and
--     the cleanup): $1949 is the *value* a CREATE_CAR_GENERATOR call returned
--     in :INITIAL, and :INITIAL is not part of this story, so there is no
--     generator index to pass - SWITCH_CAR_GENERATOR takes an index into
--     CCarGeneratorArray and answers an out-of-range one with an error.
--   * `delete_object $1007` and the `init_object #STRIPCLBDRCLSD` that
--     re-creates it (:LAWYER1_11305 and the cleanup): $1007 is the closed
--     strip-club door :INITIAL places at 97.203 -1469.731 10.578. Without its
--     handle the door is hidden with SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE
--     for the drop-off scene and shown again on the way out.
--   * `start_new_script @LAW2` and `start_new_script @CLOTH1`, and the two
--     clothes-pickup flags `$1277 = 1` / `$1265 = 1`: the hand-over to the next
--     contact is the story's (core/campaign.lua offers LAWYER2 once LAWYER1 is
--     passed, and a mission must not start another from its own teardown), and
--     the clothes script the flags belong to is not ported. The two pickups
--     themselves are created, as the SCM created them.

local mission = require("core.mission")
local cutscene = require("core.cutscene")

--[[--------------------------------------------------------------------------
    The office: LAW_1A
--------------------------------------------------------------------------]]

-- The cutscene's own set, and where the player is left standing: the door of
-- Ken's office, which is the mission's own contact point. The set and the door
-- are half the map apart in the SCM's data and both are used as given.
local OFFICE_SCENE_X, OFFICE_SCENE_Y, OFFICE_SCENE_Z = 140.6, -1367.4, 13.1
local OFFICE_DOOR_X, OFFICE_DOOR_Y, OFFICE_DOOR_Z = 119.0, -826.8, 9.8
local OFFICE_DOOR_HEADING = 60.0
local OFFICE_SCENE_RADIUS = 0.5

local OFFICE_CUTSCENE = "LAW_1A"
local OFFICE_OFFSET = { 141.441, -1366.722, 12.163 }

-- load_mission_audio 'MONO_1' as 1: the cutscene's own track, played after the
-- fade when the player did not skip it.
local OFFICE_AUDIO = { slot = 1, key = "MONO_1" }

local OFFICE_CHARS = {
    { 1, "CSPLAY" },                      -- Tommy, in his cutscene clothes
    { 2, "CSKEN" },                       -- Ken
}
local OFFICE_MODELS = {
    { 295, "LWCHARA" },                   -- the two clients
    { 296, "LWCHARB" },
    { 297, "LCFAN" },                     -- the office fan
    { 298, "INVITE" },                    -- the invitation in Ken's hand
    { 299, "LAWDOOR" },                   -- the office door
}

-- The cast in the order the SCM created it, with the animation each object
-- plays. The fan turns all through the scene, so its animation loops.
local OFFICE_CAST = {
    { 109, "CSPLAY" },
    { 110, "CSKEN" },
    { 295, "LWCHARA" },
    { 296, "LWCHARB" },
    { 297, "LCFAN", true },
    { 298, "INVITE" },
    { 299, "LAWDOOR" },
}

-- The lines, each at the millisecond the SCM waited for: LAW1_A at 520, then
-- LAW1_B at 2808, and so on to LAW1_U at 80061.
local OFFICE_LINES = {
    { 520, "LAW1_A" },
    { 2808, "LAW1_B" },
    { 8465, "LAW1_C" },
    { 12636, "LAW1_D" },
    { 18310, "LAW1_E" },
    { 23141, "LAW1_F" },
    { 29472, "LAW1_G" },
    { 34436, "LAW1_H" },
    { 38414, "LAW1_I" },
    { 43502, "LAW1_J" },
    { 45330, "LAW1_K" },
    { 48666, "LAW1_L" },
    { 52276, "LAW1_M" },
    { 54976, "LAW1_N" },
    { 57081, "LAW1_O" },
    { 60482, "LAW1_P" },
    { 63363, "LAW1_Q" },
    { 69392, "LAW1_R" },
    { 73341, "LAW1_S" },
    { 74197, "LAW1_T" },
    { 80061, "LAW1_U" },
}

-- The clock reads of the SCM's last waits: the subtitles clear at 82432 and the
-- fade out begins at 83692.
local OFFICE_CLEAR_LINES_AT = 82432
local OFFICE_FADE_OUT_AT = 83692

--[[--------------------------------------------------------------------------
    The suit shop, and Ken's car
--------------------------------------------------------------------------]]

-- $99..$101: the clothes shop the suit is picked up at. The SCM marked it with
-- sprite 28, the shop's own radar icon.
local SUIT_X, SUIT_Y, SUIT_Z = 95.4, -1135.5, 9.4
local SUIT_SPRITE = 28
local SUIT_RADIUS = { 1.5, 1.5, 3.0 }

-- print_now 'LAW1_1' / print_help 'HELP20' / flash_hud_object 8, then -1.
local SUIT_TEXT = "LAW1_1"
local SUIT_HELP = "HELP20"
local SUIT_HUD_ICON = 8

local SHOP_SCENE_X, SHOP_SCENE_Y, SHOP_SCENE_Z = 117.1, -825.6, 9.8

-- request_model 11 / 145 / 141 / 139 / 159: the driver and the four cars the
-- docks phase parks near the checkpoint.
local DRIVE_MODELS = { 11, 145, 141, 139, 159 }

-- The weather the street is forced to after the cutscene: force_weather 0.
local OFFICE_WEATHER = 0

-- 14@: model 193 (the car Ken sends), at 78.3 -1130.1 with z -100, which is
-- "on the ground" to the opcode.
local CAR_MODEL = 193
local CAR_X, CAR_Y, CAR_Z = 78.3, -1130.1, -100.0
local CAR_HEADING = 180.0

-- 13@: the driver, created inside the car. Model 11, ped type 4 (a civilian),
-- personality 16.
local DRIVER_MODEL = 11
local DRIVER_TYPE = 4
local DRIVER_PERSONALITY = 16

-- Where the player is put on foot when the suit is on, and the walk he is sent
-- on to the car door while the camera watches the car arrive.
local SUIT_SPOT = { 94.9, -1135.0, 9.4, 57.9 }        -- x, y, z, heading
local SUIT_WALK = { 96.4, -1136.7 }

-- The car's own little drive down the street, and where the driver is warped
-- out to if the player skips the scene with the cross button.
local CAR_DRIVE_TO = { 78.0, -1141.3, 9.8 }
local CAR_DRIVE_SPEED = 6.0
local CAR_DRIVE_STYLE = 3
local DRIVER_WARP = { 77.1, -1140.6, 9.4 }
local CAR_PARK = { 78.0, -1138.6, -100.0, 180.0 }     -- x, y, z, heading

-- The camera the suit scene is shot with, as the SCM set it: the shop door,
-- then a slow interpolation to the car.
local SUIT_CAM = { 94.027, -1134.1331, 10.002 }
local SUIT_LOOK = { 94.724, -1134.8199, 9.797 }
local SUIT_LOOK_END = { 94.656, -1134.754, 10.469 }
local CAR_CAM = { 91.813, -1131.116, 17.251 }
local CAR_LOOK = { 92.39, -1131.74, 16.724 }
local DRIVER_CAM = { 76.009, -1140.519, 9.861 }
local DRIVER_LOOK = { 76.83, -1139.953, 9.938 }

-- The two "wait, or press cross" windows of the scene, and the line the driver
-- says when he arrives: LAW1_12 with mission audio 1.
local SCENE_WAIT = 5000
local SCENE_WAIT_2 = 3500
local SCENE_WAIT_3 = 1000
local DRIVER_LINE = { key = "LAW1_12", time = 1200, slot = 1 }

--[[--------------------------------------------------------------------------
    Vice Port, and the party on the yacht
--------------------------------------------------------------------------]]

-- $2113..$2115: the docks checkpoint, on foot or stopped in a car.
local DOCK_X, DOCK_Y, DOCK_Z = -237.0, -1360.1, 7.07
local DOCK_RADIUS = { 4.0, 4.0, 4.0 }

-- The four cars the SCM parks around the checkpoint as scenery, twice: once
-- while the player is on his way (from 80 x 150 x 40 metres away) and once
-- after the party cutscene. Model, x, y, heading; z -100 is the ground.
local DOCK_CARS = {
    { 145, -236.6, -1374.6, 280.3 },
    { 141, -240.8, -1355.3, 99.8 },
    { 139, -244.2, -1339.2, 103.8 },
    { 159, -233.3, -1386.0, 96.8 },
}
local DOCK_CAR_Z = -100.0
local DOCK_AREA = { 80.0, 150.0, 40.0 }

-- Where the player's own car is taken away (:LAWYER1_4922) and where he is put
-- for the cutscene, then where he stands once it is over.
local DOCK_PARK_X, DOCK_PARK_Y, DOCK_PARK_Z = -246.5, -1360.5, 7.1
local DOCK_STAGE_X, DOCK_STAGE_Y, DOCK_STAGE_Z = -245.8, -1360.7, 7.1
local DOCK_STAGE_HEADING = 276.0

-- The dock camera before the cutscene: set_fixed_camera_position
-- -229.438 -1364.204 12.607, pointing at -230.424 -1364.068 12.511.
local DOCK_CAM = { -229.438, -1364.204, 12.607 }
local DOCK_LOOK = { -230.424, -1364.068, 12.511 }

-- The one place the SCM asked the model id from an object: the yacht :INITIAL
-- leaves parked at -375.499 -1322.3101 9.8112 with its path speed at 0.0
-- (:INITIAL, `create_object_no_offset $714 = init_object #YT_MAIN_BODY` and
-- `set_object_path_speed $722 speed_to 0.0`). The cutscene offset is that
-- position plus (0.003, -1.381, 3.149), which is what GET_OBJECT_COORDINATES
-- gave the SCM. There is no handle for it in this story, so the numbers are the
-- ones the SCM computed from the object it had.
local YACHT_X, YACHT_Y, YACHT_Z = -375.499, -1322.3101, 9.8112
local PARTY_OFFSET = { YACHT_X + 0.003, YACHT_Y - 1.381, YACHT_Z + 3.149 }

local PARTY_CUTSCENE = "LAW_1B"

-- #YT_MAIN_BODY, #YT_MAIN_BODY2 and #BIG_POLY_TINGS_B, by their object-table
-- slots (main.txt lines 10, 11 and 115).
local YACHT_BODY = -8
local YACHT_BODY2 = -9
local BIG_POLY = -113

-- The eighteen cargo-ship LOD models the party cutscene hides and puts back:
-- #LODCARGOSHP03 at -95 through #LODARGOHULL2 at -112, in the SCM's order.
local PARTY_LODS = {
    -95, -96, -97, -98, -99, -100, -101, -102, -103,
    -104, -105, -106, -107, -108, -109, -110, -111, -112,
}
local PARTY_LOD_X, PARTY_LOD_Y, PARTY_LOD_Z = -647.0, -1323.0, 19.9
local PARTY_LOD_RADIUS = 100.0

-- The cast: eighteen special characters in slots 1..18 (models 109..126) and
-- the two plain models 105/106 the SCM also put in the scene.
local PARTY_CHARS = {
    { 1, "CSPLAY2" },
    { 2, "CSDIAZ" },
    { 3, "CSMERC2" },
    { 4, "CSCANDY" },
    { 5, "CSGONZ" },
    { 6, "CSJEZZ" },
    { 7, "CSBJ" },
    { 8, "CSERVRA" },
    { 9, "CSRICH" },
    { 10, "CSDIREC" },
    { 11, "CGONA" },
    { 12, "DGOONA" },
    { 13, "DGOONB" },
    { 14, "CSAVERY" },
    { 15, "CSDLOVE" },
    { 16, "CSKENT" },
    { 17, "CSALSB2" },
    { 18, "CSCOLO" },
}
local PARTY_PLAIN_MODELS = { 105, 106 }

local PARTY_CAST = {
    { 109, "CSPLAY" },
    { 110, "CSDIAZ" },
    { 111, "CSMERC" },
    { 112, "CSCANDY" },
    { 113, "CSGONZ" },
    { 114, "CSJEZZ" },
    { 115, "CSBJ" },
    { 116, "CSERVRA" },
    { 117, "CSRICH" },
    { 118, "CSDIREC" },
    { 119, "CGONA" },
    { 120, "DGOONA" },
    { 121, "DGOONB" },
    { 122, "CSAVERY" },
    { 123, "CSDLOVE" },
    { 124, "CSKENT" },
    { 125, "CSALSB" },
    { 126, "CSCOLO" },
    { 105, "WFYG1" },
    { 106, "WFYG2" },
}

-- The lines, at the SCM's own marks: LAWP_1 at 11329 through LAWP_54 at
-- 151669, then the big 'BEACH1' card and the fade at 152669.
local PARTY_LINES = {
    { 11329, "LAWP_1" },
    { 13188, "LAWP_2" },
    { 16708, "LAWP_3" },
    { 20045, "LAWP_4" },
    { 22161, "LAWP_5" },
    { 26685, "LAWP_6" },
    { 28985, "LAWP_7" },
    { 30685, "LAWP_8" },
    { 35229, "LAWP_9" },
    { 38229, "LAWP_10" },
    { 40853, "LAWP_11" },
    { 42509, "LAWP_12" },
    { 44583, "LAWP_13" },
    { 47037, "LAWP_14" },
    { 52149, "LAWP_15" },
    { 53893, "LAWP_16" },
    { 55613, "LAWP_17" },
    { 56697, "LAWP_18" },
    { 59025, "LAWP_19" },
    { 62885, "LAWP_20" },
    { 68309, "LAWP_21" },
    { 70783, "LAWP_22" },
    { 73163, "LAWP_23" },
    { 77173, "LAWP_24" },
    { 79309, "LAWP_25" },
    { 82073, "LAWP_26" },
    { 84485, "LAWP_27" },
    { 86381, "LAWP_28" },
    { 89181, "LAWP_29" },
    { 90941, "LAWP_30" },
    { 95519, "LAWP_31" },
    { 96827, "LAWP_32" },
    { 99557, "LAWP_33" },
    { 100981, "LAWP_34" },
    { 102213, "LAWP_35" },
    { 106309, "LAWP_36" },
    { 108929, "LAWP_37" },
    { 112581, "LAWP_38" },
    { 114053, "LAWP_39" },
    { 115737, "LAWP_40" },
    { 117845, "LAWP_41" },
    { 119447, "LAWP_42" },
    { 120817, "LAWP_43" },
    { 125301, "LAWP_44" },
    { 128354, "LAWP_45" },
    { 130562, "LAWP_46" },
    { 134137, "LAWP_47" },
    { 139457, "LAWP_48" },
    { 140909, "LAWP_49" },
    { 143688, "LAWP_50" },
    { 144983, "LAWP_51" },
    { 147884, "LAWP_52" },
    { 150069, "LAWP_53" },
    { 151669, "LAWP_54" },
}
local PARTY_CLEAR_AT = 152669
local PARTY_CARD = "BEACH1"

--[[--------------------------------------------------------------------------
    Mercedes and the Pole Position club
--------------------------------------------------------------------------]]

-- $2099: Mercedes, model 111 (special character slot 3, 'IGMERC2'), ped type 5,
-- walk style 46, created where the SCM put her: by the dockside.
local MERC_MODEL = 111
local MERC_TYPE = 5
local MERC_ANIM_GROUP = 46
local MERC_X, MERC_Y, MERC_Z = -244.5, -1362.1, 7.1
local MERC_HEADING = 276.0

-- $2110..$2112: the club checkpoint.
local CLUB_X, CLUB_Y, CLUB_Z = 101.8, -1479.1, 10.4
local CLUB_RADIUS = { 2.5, 2.5, 3.0 }

-- Where Mercedes is put down, and the two walks she takes to the club door.
local DROP_X, DROP_Y, DROP_Z, DROP_HEADING = 98.1, -1475.3, 9.4, 33.0
local DROP_WALK = { 97.0, -1471.4, 0.4, 0.4 }
local DOOR_WALK = { 93.5, -1464.9, 1.5, 1.5 }
local WALK_TIMEOUT = 10000

-- The drop-off cameras.
local DROP_CAM = { 93.918, -1480.097, 10.341 }
local DROP_LOOK = { 94.234, -1479.158, 10.476 }
local DOOR_CAM = { 98.558, -1472.228, 9.79 }
local DOOR_LOOK = { 97.862, -1471.546, 10.0 }

-- The closed strip-club door :INITIAL places here (see the note at the top):
-- #STRIPCLBDRCLSD at object-table slot -23.
local STRIP_DOOR_X, STRIP_DOOR_Y, STRIP_DOOR_Z = 97.203, -1469.731, 10.578
local STRIP_DOOR = -23
local STRIP_DOOR_RADIUS = 100.0

-- locate_player_any_means_char_3d $player_char 0 $2099 radius 30.0 30.0 10.0:
-- the box the SCM asked about, around Mercedes, to decide whether her blip is up.
local MERC_NEAR = { 30.0, 30.0, 10.0 }

--[[--------------------------------------------------------------------------
    The mission's own state

    The SCM's locals: 13@ (the driver), 14@ (his car), $2099 (Mercedes), the
    four parked cars, the player's own car ($2108 and its stored numbers) and
    the flags 12@/2@/$38/$33/$34/$39/$40/$58/$2100/$2106/$2107.
--------------------------------------------------------------------------]]

local state = {
    player = nil,
    cutscene = false,          -- a cutscene is up and has to be cleared
    marker = nil,              -- the coordinate marker: $59, then $19
    mercBlip = nil,            -- the blip above Mercedes: 5@
    car = nil,                 -- 14@
    driver = nil,              -- 13@
    mercedes = nil,            -- $2099
    parked = {},               -- $2102..$2105
    kept = nil,                -- $2107 and the car it describes
    setPiece = nil,            -- $2101, the big poly the cutscene stands on
}

local markers = {}

--- The one coordinate marker at a time: REMOVE_BLIP before every add, so two
--- can never sit on the same place, and the same marker is never added twice.
---@param blip integer
---@return integer
local function putMarker(blip)
    markers.drop()
    state.marker = blip
    return blip
end

--- Takes the coordinate marker off the map (remove_blip $59 / $19).
function markers.drop()
    if state.marker ~= nil then
        cmd.REMOVE_BLIP(state.marker)
        state.marker = nil
    end
end

--- Takes the blip above Mercedes off the map (remove_blip 5@).
function markers.dropAbove()
    if state.mercBlip ~= nil then
        cmd.REMOVE_BLIP(state.mercBlip)
        state.mercBlip = nil
    end
end

--- remove_blip $19 / $59 / 5@: every blip this mission owns.
function markers.clearAll()
    markers.drop()
    markers.dropAbove()
end

--[[--------------------------------------------------------------------------
    Small helpers
--------------------------------------------------------------------------]]

--- Waits for the screen to stop fading: the SCM's
--- "if get_fading_status ... wait 0" loops.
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
        cutscene.say(line[2])
    end
end

--- print_now with a mission audio line under it, for the lines the SCM said
--- while the player was busy driving: the sound starts and the subtitle goes
--- up, and the call does not wait for either.
---@param line table { key, time, slot }
local function sayOverAudio(line)
    cmd.PRINT_NOW(line.key, line.time, 1)
    if cmd.HAS_MISSION_AUDIO_LOADED(line.slot) then
        cmd.PLAY_MISSION_AUDIO(line.slot)
    end
end

--- MAIN.SCM's `if not is_char_dead`: the player ped and every character the
--- mission made are asked the same way.
---@param handle integer
---@return boolean
local function dead(handle)
    return cmd.IS_CHAR_DEAD(handle)
end

--[[--------------------------------------------------------------------------
    Failure

    The SCM fails the mission for one thing only: Mercedes dying. The player
    being wasted or busted is the framework's own check, made after every wait
    (core/mission.lua), and the car being wrecked never fails this mission in
    the SCM - it only guards the driver's objectives - so it is not a failure
    here either.

    `print_now 'LAW1_4' time 5000 1` is the line the SCM printed before M_FAIL
    at :LAWYER1_12160, and :LAWYER1_10458 / _11189 / _11711 are the three
    places it asked.
--------------------------------------------------------------------------]]

---@return string|nil
local function failReason()
    if state.mercedes ~= nil and dead(state.mercedes) then
        cmd.PRINT_NOW("LAW1_4", 5000, 1)
        return "Mercedes is dead"
    end
    return nil
end

--[[--------------------------------------------------------------------------
    The office
--------------------------------------------------------------------------]]

--- The block's opening (:LAWYER1_36 to :LAWYER1_406): the text, the cast and
--- the set, and the player held still out of sight.
---@param m missionContext
local function prepareOffice(m)
    cmd.SCRIPT_NAME("LAWYER1")                                 -- script_name 'LAWYER1'
    m:wait(0)                                                  -- wait 0
    cmd.LOAD_MISSION_TEXT("LAWYER1")                           -- load_mission_text 'LAWYER1'
    cmd.SET_SHORTCUT_DROPOFF_POINT_FOR_MISSION(110.6, -824.2, 9.6, 327.9)
    cmd.CLEAR_HELP()                                           -- clear_help
    -- The SCM then zeroes 12@, $58, 2@, $2100, $2106, $33, $34, $38, $39,
    -- $40 and $2107. They are locals of this file and start at their zero
    -- value; a second run through `start()` gets fresh ones.

    local player = cmd.GET_PLAYER_CHAR(0)
    state.player = player

    -- undress_char $player_actor skin_to 'PLAYER' - the cutscene plays its own
    -- version of Tommy, and the street clothes come back off him.
    if not dead(player) then
        cmd.UNDRESS_CHAR(player, "PLAYER")
        cmd.LOAD_ALL_MODELS_NOW()
        if not dead(player) then
            cmd.DRESS_CHAR(player)
        end
    end

    cmd.LOAD_MISSION_AUDIO(OFFICE_AUDIO.slot, OFFICE_AUDIO.key)  -- load_mission_audio 'MONO_1' as 1
    cmd.SET_AREA_VISIBLE(6)                                     -- set_area_visible 6
    for _, char in ipairs(OFFICE_CHARS) do
        cmd.LOAD_SPECIAL_CHARACTER(char[1], char[2])
    end
    for _, model in ipairs(OFFICE_MODELS) do
        cmd.LOAD_SPECIAL_MODEL(model[1], model[2])
    end
    cmd.LOAD_ALL_MODELS_NOW()                                   -- load_all_models_now

    -- The SCM waited in two groups; one wait for everything is the same.
    waitForChars(m, OFFICE_CHARS)
    waitForModels(m, { 295, 296, 297, 298, 299 })

    cmd.LOAD_SCENE(OFFICE_SCENE_X, OFFICE_SCENE_Y, OFFICE_SCENE_Z)
end

--- The LAW_1A cutscene (:LAWYER1_406 to :LAWYER1_1914).
---@param m missionContext
local function playOfficeCutscene(m)
    buildCutscene(OFFICE_CUTSCENE, OFFICE_OFFSET, OFFICE_CAST)

    -- clear_area 1 / set_player_coordinates / set_player_heading: the player is
    -- taken to the office door, which is where the cutscene is staged.
    cmd.CLEAR_AREA(OFFICE_DOOR_X, OFFICE_DOOR_Y, OFFICE_DOOR_Z,
        OFFICE_SCENE_RADIUS, 1)
    cmd.SET_PLAYER_COORDINATES(0, OFFICE_DOOR_X, OFFICE_DOOR_Y, OFFICE_DOOR_Z)
    cmd.SET_PLAYER_HEADING(0, OFFICE_DOOR_HEADING)

    playback.fade(1500, 1)                     -- do_fade 1 1500
    cmd.SWITCH_RUBBISH(0)                      -- switch_rubbish 0
    cmd.SWITCH_STREAMING(1)                    -- switch_streaming 1
    cutscene.start()                           -- start_cutscene

    sayLines(OFFICE_LINES)
    cutscene.untilTime(OFFICE_CLEAR_LINES_AT)
    cutscene.clearPrints()                     -- clear_prints
    cutscene.untilTime(OFFICE_FADE_OUT_AT)
    playback.fade(1500, 0)                     -- do_fade 0 1500
    cutscene.clearPrints()                     -- clear_prints
    m:wait(1000)                               -- wait 1000

    -- The cutscene's track, only when the player sat through it: after a skip
    -- the sound is all that is left, and the SCM plays it out.
    if not cutscene.skipped() and cmd.HAS_MISSION_AUDIO_LOADED(OFFICE_AUDIO.slot) then
        cmd.PLAY_MISSION_AUDIO(OFFICE_AUDIO.slot)
        m:waitUntil(function()
            return cmd.HAS_MISSION_AUDIO_FINISHED(OFFICE_AUDIO.slot)
        end)
    end

    waitForFade(m)
end

--- The street again (:LAWYER1_1938 to :LAWYER1_2242): the set put away, the
--- models for the docks drive requested, the weather and the suit marker.
---@param m missionContext
local function returnToTheStreet(m)
    cmd.SWITCH_RUBBISH(1)                      -- switch_rubbish 1
    cutscene.clear()                           -- clear_cutscene
    state.cutscene = false
    cmd.SET_CAMERA_IN_FRONT_OF_PLAYER()        -- set_camera_in_front_of_player
    for _, char in ipairs(OFFICE_CHARS) do
        cmd.UNLOAD_SPECIAL_CHARACTER(char[1])
    end
    for _, model in ipairs(OFFICE_MODELS) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model[1])
    end
    cmd.SET_AREA_VISIBLE(0)                    -- set_area_visible 0
    cmd.LOAD_SCENE(SHOP_SCENE_X, SHOP_SCENE_Y, SHOP_SCENE_Z)

    for _, model in ipairs(DRIVE_MODELS) do
        cmd.REQUEST_MODEL(model)
    end
    m:wait(500)                                -- wait 500
    playback.fade(1500, 1)                     -- do_fade 1 1500
    waitForModels(m, DRIVE_MODELS)

    cmd.FORCE_WEATHER(OFFICE_WEATHER)          -- force_weather 0

    -- switch_car_generator $1949 cars_to_generate_to 0: nothing to switch here,
    -- because $1949 is a generator :INITIAL created (see the note at the top).

    -- The $99/$2113/$2110 coordinate triples the SCM stored are the constants
    -- at the top of this file.

    cmd.PRINT_NOW(SUIT_TEXT, 10000, 1)         -- print_now 'LAW1_1' time 10000 1

    -- add_sprite_blip_for_coord $59 = create_marker 28 at $99 $100 $101. The
    -- opcode's parameters are (x, y, z, sprite), which is the order the Lua
    -- command takes; the SCM's listing prints the sprite first.
    putMarker(cmd.ADD_SPRITE_BLIP_FOR_COORD(SUIT_X, SUIT_Y, SUIT_Z, SUIT_SPRITE))

    m:wait(3500)                               -- wait 3500
    cmd.PRINT_HELP(SUIT_HELP)                  -- print_help 'HELP20'
    cmd.FLASH_HUD_OBJECT(SUIT_HUD_ICON)        -- flash_hud_object 8
    m:wait(2000)                               -- wait 2000
    cmd.FLASH_HUD_OBJECT(-1)                   -- flash_hud_object -1
end

--[[--------------------------------------------------------------------------
    The suit, and Ken's car
--------------------------------------------------------------------------]]

--- The suit scene (:LAWYER1_2242 to :LAWYER1_3514).
---@param m missionContext
local function changeIntoTheSuit(m)
    local player = state.player

    -- locate_player_on_foot_3d $player_char 1 95.4 -1135.5 9.4 radius 1.5 1.5 3.0
    m:waitUntil(function()
        return cmd.LOCATE_PLAYER_ON_FOOT_3D(0, SUIT_X, SUIT_Y, SUIT_Z,
            SUIT_RADIUS[1], SUIT_RADIUS[2], SUIT_RADIUS[3], 0)
    end)

    markers.drop()                             -- remove_blip $59

    cmd.SET_PLAYER_CONTROL(0, 0)               -- set_player_control ... False
    cmd.SWITCH_WIDESCREEN(1)                   -- switch_widescreen 1
    cmd.REQUEST_MODEL(CAR_MODEL)               -- request_model 193
    cmd.SET_FIXED_CAMERA_POSITION(CAR_CAM[1], CAR_CAM[2], CAR_CAM[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(CAR_LOOK[1], CAR_LOOK[2], CAR_LOOK[3], 2)
    cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(player, SUIT_WALK[1], SUIT_WALK[2])
    m:wait(1300)                               -- wait 1300

    playback.fade(1000, 0)                     -- do_fade 0 1000
    waitForFade(m)
    m:waitUntil(function() return cmd.HAS_MODEL_LOADED(CAR_MODEL) end)

    -- if is_wanted_level_greater $player_char wanted_level > 2: clear_wanted_level
    if cmd.IS_WANTED_LEVEL_GREATER(0, 2) then
        cmd.CLEAR_WANTED_LEVEL(0)
    end

    -- undress_char $player_actor skin_to 'PLAYER2' / dress_char: the suit.
    if not dead(player) then
        cmd.UNDRESS_CHAR(player, "PLAYER2")
        cmd.LOAD_ALL_MODELS_NOW()
        if not dead(player) then
            cmd.DRESS_CHAR(player)
        end
    end

    cmd.LOAD_MISSION_AUDIO(1, "LAW1_7")
    cmd.LOAD_MISSION_AUDIO(2, "LAW1_8")

    cmd.CLEAR_AREA(SUIT_SPOT[1], SUIT_SPOT[2], SUIT_SPOT[3], 1.0, 0)
    cmd.SET_CHAR_OBJ_NO_OBJ(player)
    cmd.SET_PLAYER_COORDINATES(0, SUIT_SPOT[1], SUIT_SPOT[2], SUIT_SPOT[3])
    cmd.SET_PLAYER_HEADING(0, SUIT_SPOT[4])
    cmd.SET_CURRENT_PLAYER_WEAPON(0, 0)        -- set_current_player_weapon ... 0

    cmd.CLEAR_AREA(CAR_X, CAR_Y, 9.8, 8.0, 0)
    state.car = cmd.CREATE_CAR(CAR_MODEL, CAR_X, CAR_Y, CAR_Z)
    cmd.SET_CAR_HEADING(state.car, CAR_HEADING)

    -- create_char_inside_car 13@ = create_actor 4 11 in_car 14@. The opcode's
    -- parameters are (car, ped type, model), which is the order the Lua command
    -- takes. This is the driver, not the player: the player stays on foot, and
    -- the door-opening animation is the objective 13@ gets later, on his own
    -- handle, in the docks phase.
    state.driver = cmd.CREATE_CHAR_INSIDE_CAR(state.car, DRIVER_TYPE, DRIVER_MODEL)
    cmd.SET_CHAR_PERSONALITY(state.driver, DRIVER_PERSONALITY)
    cmd.CLEAR_CHAR_THREAT_SEARCH(state.driver)
    cmd.SET_CAR_CRUISE_SPEED(state.car, 0.0)

    playback.fade(1500, 1)                     -- do_fade 1 1500
    cmd.SET_FIXED_CAMERA_POSITION(SUIT_CAM[1], SUIT_CAM[2], SUIT_CAM[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(SUIT_LOOK[1], SUIT_LOOK[2], SUIT_LOOK[3], 2)
    m:wait(1000)                               -- wait 1000
    cmd.SET_INTERPOLATION_PARAMETERS(5.0, 3000)
    cmd.SET_FIXED_CAMERA_POSITION(SUIT_CAM[1], SUIT_CAM[2], SUIT_CAM[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(SUIT_LOOK_END[1], SUIT_LOOK_END[2], SUIT_LOOK_END[3], 1)

    -- The SCM's first window only ends the wait; it does not set $58.
    waitForCross(m, SCENE_WAIT)

    if not cmd.IS_CAR_DEAD(state.car) then
        cmd.CLEAR_AREA(CAR_X, CAR_Y, 9.8, 8.0, 0)
        cmd.CAR_GOTO_COORDINATES(state.car, CAR_DRIVE_TO[1], CAR_DRIVE_TO[2], CAR_DRIVE_TO[3])
        cmd.SET_CAR_CRUISE_SPEED(state.car, CAR_DRIVE_SPEED)
        cmd.SET_CAR_DRIVING_STYLE(state.car, CAR_DRIVE_STYLE)
    end
    if not dead(state.driver) then
        cmd.PLAYER_LOOK_AT_CHAR_ALWAYS(0, state.driver)
    end

    cmd.CLEAR_AREA(CAR_X, CAR_Y, 9.8, 10.0, 0)
    cmd.CLEAR_AREA(CAR_DRIVE_TO[1], -1143.3, 9.8, 10.0, 0)
    cmd.SET_FIXED_CAMERA_POSITION(DRIVER_CAM[1], DRIVER_CAM[2], DRIVER_CAM[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(DRIVER_LOOK[1], DRIVER_LOOK[2], DRIVER_LOOK[3], 2)
    m:wait(500)                                -- wait 500

    sayOverAudio(DRIVER_LINE)                  -- play_mission_audio 1 / print_now 'LAW1_12'

    local skipped = waitForCross(m, SCENE_WAIT_2)
    if not skipped then
        -- After the window the driver gets out of the car on his own.
        if not dead(state.driver) and not cmd.IS_CAR_DEAD(state.car)
            and cmd.IS_CHAR_IN_CAR(state.driver, state.car) then
            cmd.SET_CHAR_OBJ_LEAVE_CAR(state.driver, state.car)
        end
        skipped = waitForCross(m, SCENE_WAIT_3)
    end

    if skipped then
        -- $58 = 1: the fade the SCM plays over warping the driver out and
        -- moving the car on down the road.
        playback.fade(1000, 0)
        m:wait(1000)
        if not dead(state.driver) and not cmd.IS_CAR_DEAD(state.car)
            and cmd.IS_CHAR_IN_CAR(state.driver, state.car) then
            cmd.WARP_CHAR_FROM_CAR_TO_COORD(state.driver, DRIVER_WARP[1], DRIVER_WARP[2], DRIVER_WARP[3])
            cmd.CLEAR_AREA(DRIVER_WARP[1], DRIVER_WARP[2], DRIVER_WARP[3], 1.0, 0)
            cmd.SET_CAR_COORDINATES(state.car, CAR_PARK[1], CAR_PARK[2], CAR_PARK[3])
            cmd.SET_CAR_HEADING(state.car, CAR_PARK[4])
        end
        playback.fade(1000, 1)
    end

    cmd.STOP_PLAYER_LOOKING(0)                 -- stop_player_looking $player_char
    cmd.SET_CAMERA_IN_FRONT_OF_PLAYER()
    playback.restoreJumpcut()                  -- restore_camera_jumpcut
    cmd.SET_PLAYER_CONTROL(0, 1)               -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                   -- switch_widescreen 0
    cmd.SET_CHAR_OBJ_NO_OBJ(player)

    if not cmd.IS_CAR_DEAD(state.car) then
        cmd.MARK_CAR_AS_NO_LONGER_NEEDED(state.car)   -- mark_car_as_no_longer_needed
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(CAR_MODEL)
    end
    cmd.PRINT_NOW("LAW1_2", 10000, 1)          -- print_now 'LAW1_2' time 10000 1
end

--[[--------------------------------------------------------------------------
    The drive to the docks
--------------------------------------------------------------------------]]

--- Creates the four cars the SCM parks around the checkpoint (both times it
--- does it: :LAWYER1_4109 while the player is on his way, and :LAWYER1_9712
--- after the cutscene).
local function parkDockCars()
    state.parked = {}
    for _, car in ipairs(DOCK_CARS) do
        local handle = cmd.CREATE_CAR(car[1], car[2], car[3], DOCK_CAR_Z)
        cmd.SET_CAR_HEADING(handle, car[4])
        state.parked[#state.parked + 1] = handle
    end
end

--- The checkpoint loop (:LAWYER1_3594 to :LAWYER1_4304): drive to the docks,
--- with the driver of Ken's car following and complaining, and the four cars
--- parked as the player comes near.
---@param m missionContext
local function driveToTheDocks(m)
    local car, driver = state.car, state.driver

    -- add_blip_for_coord $19 = create_checkpoint_at $2113 $2114 $2115
    putMarker(cmd.ADD_BLIP_FOR_COORD(DOCK_X, DOCK_Y, DOCK_Z))

    -- The SCM's $2106, 2@, $2100 and TIMERA/TIMERB.
    local driverSentWalking = false
    local driverNoticed = false
    local dockCarsParked = false
    local timerA, timerB = m:now(), m:now()

    local function atTheDocks()
        return cmd.LOCATE_STOPPED_PLAYER_IN_CAR_3D(0, DOCK_X, DOCK_Y, DOCK_Z,
                   DOCK_RADIUS[1], DOCK_RADIUS[2], DOCK_RADIUS[3], 0)
            or cmd.LOCATE_PLAYER_ON_FOOT_3D(0, DOCK_X, DOCK_Y, DOCK_Z,
                   DOCK_RADIUS[1], DOCK_RADIUS[2], DOCK_RADIUS[3], 0)
    end

    while not atTheDocks() do
        m:wait(0)

        -- if $2106 == 0 and the driver is out of his car: send him walking.
        if not driverSentWalking and not dead(driver) and not cmd.IS_CAR_DEAD(car)
            and not cmd.IS_CHAR_IN_CAR(driver, car) then
            cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(driver, 74.9, -1177.6)
            driverSentWalking = true
        end

        if not driverNoticed then
            -- if and not dead(13) not dead(14) and the player is near him in
            -- the car: he runs after it, shouting (LAW1_13, audio 2).
            if not dead(driver) and not cmd.IS_CAR_DEAD(car)
                and cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_3D(0, driver, 20.0, 20.0, 10.0, 0)
                and cmd.IS_PLAYER_IN_CAR(0, car) then
                cmd.SET_CHAR_RUNNING(driver, 1)
                cmd.SET_CHAR_THREAT_SEARCH(driver, 1)
                driverNoticed = true
                timerA, timerB = m:now(), m:now()
                if cmd.HAS_MISSION_AUDIO_LOADED(2) then
                    cmd.PLAY_MISSION_AUDIO(2)
                    cmd.PRINT_NOW("LAW1_13", 1000, 1)
                    timerB, timerA = m:now(), m:now()
                end
            end
        elseif not dead(driver) and not cmd.IS_CAR_DEAD(car) then
            if not cmd.IS_CHAR_IN_CAR(driver, car) then
                if cmd.IS_CHAR_HEALTH_GREATER(driver, 99) then
                    if m:now() - timerA <= 3000 then
                        cmd.SET_CHAR_WAIT_STATE(driver, 16, 1000)
                        cmd.TURN_CHAR_TO_FACE_PLAYER(driver, 0)
                    else
                        cmd.SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER(driver, car)
                    end
                elseif m:now() - timerB > 2000 then
                    cmd.SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER(driver, car)
                end
            else
                -- He has the car back: he drives it off, slowly.
                cmd.SET_CAR_CRUISE_SPEED(car, 15.0)
                cmd.CAR_GOTO_COORDINATES(car, 505.9, 61.0, 11.0)
                cmd.SET_CAR_DRIVING_STYLE(car, 2)
            end
        end

        -- if $2100 == 0 and the player is within 80 x 150 x 40 of the docks.
        if not dockCarsParked then
            if cmd.LOCATE_PLAYER_ANY_MEANS_3D(0, DOCK_X, DOCK_Y, DOCK_Z,
                DOCK_AREA[1], DOCK_AREA[2], DOCK_AREA[3], 0) then
                parkDockCars()
                dockCarsParked = true
            end
        end
    end
end

--[[--------------------------------------------------------------------------
    Vice Port: the party on the yacht
--------------------------------------------------------------------------]]

--- Puts the player's car away and stages the party cutscene
--- (:LAWYER1_4304 to :LAWYER1_5606).
---@param m missionContext
local function arriveAtTheDocks(m)
    markers.drop()                             -- remove_blip $19

    cmd.SET_PLAYER_CONTROL(0, 0)               -- set_player_control ... False
    cmd.SWITCH_WIDESCREEN(1)                   -- switch_widescreen 1
    cmd.SET_FIXED_CAMERA_POSITION(DOCK_CAM[1], DOCK_CAM[2], DOCK_CAM[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(DOCK_LOOK[1], DOCK_LOOK[2], DOCK_LOOK[3], 2)
    m:wait(1000)                               -- wait 1000
    playback.fade(1500, 0)                     -- do_fade 0 1500
    cmd.PRINT_BIG("LAW_1", 20000, 2)           -- print_big 'LAW_1' 20000 ms 2
    waitForFade(m)

    -- The cargo ships' LODs go so the yacht's set has the harbour to itself.
    for _, model in ipairs(PARTY_LODS) do
        cmd.SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE(
            PARTY_LOD_X, PARTY_LOD_Y, PARTY_LOD_Z, PARTY_LOD_RADIUS, model, 0)
    end

    -- if is_player_in_any_car: store_car_player_is_in $2108 = player ...; the
    -- car is warped out of, deleted, and asked for again after the cutscene.
    if cmd.IS_PLAYER_IN_ANY_CAR(0) then
        local heldCar = cmd.STORE_CAR_PLAYER_IS_IN(0)
        local hx, hy, hz = cmd.GET_CAR_COORDINATES(heldCar)
        local heading = cmd.GET_CAR_HEADING(heldCar)
        local colour1, colour2 = cmd.GET_CAR_COLOURS(heldCar)
        local model = cmd.GET_CAR_MODEL(heldCar)
        if cmd.IS_PLAYER_IN_CAR(0, heldCar) then
            cmd.WARP_PLAYER_FROM_CAR_TO_COORD(0, DOCK_PARK_X, DOCK_PARK_Y, DOCK_PARK_Z)
            cmd.DELETE_CAR(heldCar)
            state.kept = {
                model = model,
                x = hx, y = hy, z = hz,
                heading = heading,
                colour1 = colour1, colour2 = colour2,
            }
        end
    else
        cmd.SET_PLAYER_COORDINATES(0, DOCK_PARK_X, DOCK_PARK_Y, DOCK_PARK_Z)
    end

    for _, handle in ipairs(state.parked) do
        cmd.DELETE_CAR(handle)
    end
    state.parked = {}

    if not dead(state.driver) then
        cmd.MARK_CHAR_AS_NO_LONGER_NEEDED(state.driver)
        state.driver = nil
    end
    for _, model in ipairs({ CAR_MODEL, 11, 145, 141, 139, 159 }) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    end

    -- The SCM waits up to five seconds for the player to be able to start a
    -- mission, so the cutscene does not begin while he is still in a script's
    -- hands: "if not can_player_start_mission ... 5000 > $30".
    local started = m:now()
    m:waitUntil(function()
        return cmd.CAN_PLAYER_START_MISSION(0) or m:now() - started > 5000
    end)

    cmd.MAKE_PLAYER_SAFE_FOR_CUTSCENE(0)
    cmd.SWITCH_RUBBISH(0)                      -- switch_rubbish 0
    cmd.SWITCH_WORLD_PROCESSING(0)             -- switch_world_processing 0
    cmd.SWITCH_STREAMING(0)                    -- switch_streaming 0
    cutscene.disableShadows()                  -- disable_cutscene_shadows
    cutscene.removeEverything()                -- remove_everything_for_huge_cutscene

    for _, char in ipairs(PARTY_CHARS) do
        cmd.LOAD_SPECIAL_CHARACTER(char[1], char[2])
    end
    for _, model in ipairs(PARTY_PLAIN_MODELS) do
        cmd.REQUEST_MODEL(model)
    end
    for _, model in ipairs({ YACHT_BODY, YACHT_BODY2, BIG_POLY }) do
        cmd.REQUEST_MODEL(model)
    end
    cmd.LOAD_ALL_MODELS_NOW()

    -- The SCM waited for the eighteen characters, the two plain models and the
    -- three set models in four groups; one wait for all of them is the same.
    waitForChars(m, PARTY_CHARS)
    waitForModels(m, { 105, 106, YACHT_BODY, YACHT_BODY2, BIG_POLY })

    buildCutscene(PARTY_CUTSCENE, PARTY_OFFSET, PARTY_CAST)

    -- create_object_no_offset $2101 = init_object #BIG_POLY_TINGS_B at $448...
    -- The SCM asked the yacht for its coordinates a second time just before, so
    -- this is the same point the offset came from.
    state.setPiece = cmd.CREATE_OBJECT_NO_OFFSET(BIG_POLY, YACHT_X, YACHT_Y, YACHT_Z)

    playback.fade(1500, 1)                     -- do_fade 1 1500
    cmd.SWITCH_RUBBISH(0)                      -- switch_rubbish 0
    cutscene.start()                           -- start_cutscene
    cutscene.clearPrints()                     -- clear_prints

    sayLines(PARTY_LINES)
    cutscene.untilTime(PARTY_CLEAR_AT)
    cutscene.clearPrints()                     -- clear_prints
    cmd.PRINT_BIG(PARTY_CARD, 3000, 2)         -- print_big 'BEACH1' 3000 ms 2
    playback.fade(1500, 0)                     -- do_fade 0 1500
    cutscene.clearPrints()                     -- clear_prints
    waitForFade(m)

    cmd.SWITCH_RUBBISH(1)                      -- switch_rubbish 1
    cutscene.clear()                           -- clear_cutscene
    state.cutscene = false
    for _, char in ipairs(PARTY_CHARS) do
        cmd.UNLOAD_SPECIAL_CHARACTER(char[1])
    end
    for _, model in ipairs(PARTY_PLAIN_MODELS) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    end
    if state.setPiece ~= nil then
        cmd.DELETE_OBJECT(state.setPiece)      -- delete_object $2101
        state.setPiece = nil
    end
    cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(BIG_POLY)

    for _, model in ipairs(PARTY_LODS) do
        cmd.SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE(
            PARTY_LOD_X, PARTY_LOD_Y, PARTY_LOD_Z, PARTY_LOD_RADIUS, model, 1)
    end
end

--- Mercedes, and the club blip (:LAWYER1_9620 to :LAWYER1_10343).
---@param m missionContext
local function collectMercedes(m)
    -- load_special_character 3 'IGMERC2' and the two voice slots.
    cmd.LOAD_SPECIAL_CHARACTER(3, "IGMERC2")
    cmd.LOAD_MISSION_AUDIO(1, "LAW1_1")
    cmd.LOAD_MISSION_AUDIO(2, "LAW1_2")

    for _, model in ipairs({ CAR_MODEL, 145, 141, 139, 159 }) do
        cmd.REQUEST_MODEL(model)
    end
    cmd.REQUEST_COLLISION(DOCK_PARK_X, DOCK_PARK_Y)
    cmd.LOAD_ALL_MODELS_NOW()
    cmd.SWITCH_STREAMING(1)                    -- switch_streaming 1
    cmd.SWITCH_WORLD_PROCESSING(1)             -- switch_world_processing 1

    m:waitUntil(function() return cmd.HAS_SPECIAL_CHARACTER_LOADED(3) end)
    waitForModels(m, { CAR_MODEL, 145, 141, 139, 159 })

    -- The six clear_area calls of :LAWYER1_9712.
    cmd.CLEAR_AREA(DOCK_PARK_X, DOCK_PARK_Y, DOCK_PARK_Z, 1.0, 1)
    cmd.CLEAR_AREA(-249.1, -1362.1, DOCK_PARK_Z, 1.0, 1)
    cmd.CLEAR_AREA(-236.6, -1374.6, DOCK_PARK_Z, 1.0, 1)
    cmd.CLEAR_AREA(-240.8, -1355.3, DOCK_PARK_Z, 1.0, 1)
    cmd.CLEAR_AREA(-244.2, -1339.2, DOCK_PARK_Z, 1.0, 1)
    cmd.CLEAR_AREA(-233.3, -1386.0, DOCK_PARK_Z, 1.0, 1)

    parkDockCars()

    -- if $2107 == 1: the player's car comes back, painted as it was.
    if state.kept ~= nil then
        local kept = state.kept
        cmd.REQUEST_MODEL(kept.model)
        cmd.LOAD_ALL_MODELS_NOW()
        local handle = cmd.CREATE_CAR(kept.model, kept.x, kept.y, kept.z)
        cmd.SET_CAR_HEADING(handle, kept.heading)
        cmd.CHANGE_CAR_COLOUR(handle, kept.colour1, kept.colour2)
    end

    cmd.LOAD_SCENE(DOCK_STAGE_X, DOCK_STAGE_Y, DOCK_STAGE_Z)
    cmd.SET_PLAYER_COORDINATES(0, DOCK_STAGE_X, DOCK_STAGE_Y, DOCK_STAGE_Z)
    cmd.SET_PLAYER_HEADING(0, DOCK_STAGE_HEADING)

    -- $2099 = create_actor_pedtype 5 model 111 at -244.5 -1362.1 7.1
    state.mercedes = cmd.CREATE_CHAR(MERC_TYPE, MERC_MODEL, MERC_X, MERC_Y, MERC_Z)
    cmd.SET_CHAR_CANT_BE_DRAGGED_OUT(state.mercedes, 1)
    cmd.SET_CHAR_STAY_IN_CAR_WHEN_JACKED(state.mercedes, 1)
    -- The SCM made a blip above her here and removed it in the next line
    -- (add_blip_for_char 5@ = create_marker_above_actor $2099; remove_blip 5@),
    -- which leaves nothing on the map: the blip is only ever shown from the
    -- loop below, when the player is far from her.
    cmd.SET_CHAR_HEADING(state.mercedes, MERC_HEADING)
    cmd.SET_ANIM_GROUP_FOR_CHAR(state.mercedes, MERC_ANIM_GROUP)
    cmd.SET_CHAR_RUNNING(state.mercedes, 1)
    cmd.SET_PLAYER_AS_LEADER(state.mercedes, 0)

    playback.restoreJumpcut()                  -- restore_camera_jumpcut
    cmd.SET_CAMERA_BEHIND_PLAYER()             -- set_camera_behind_player
    cmd.SET_PLAYER_CONTROL(0, 1)               -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                   -- switch_widescreen 0
    m:wait(500)                                -- wait 500
    playback.fade(1500, 1)                     -- do_fade 1 1500

    if dead(state.mercedes) then
        -- The SCM's own early failure: print_now 'LAW1_4', then M_FAIL.
        cmd.PRINT_NOW("LAW1_4", 5000, 1)
        m:fail("Mercedes is dead")
    end

    cmd.PRINT_NOW("LAW1_3", 5000, 1)           -- print_now 'LAW1_3' time 5000 1

    -- add_blip_for_coord $19 = create_checkpoint_at $2110 $2111 $2112
    putMarker(cmd.ADD_BLIP_FOR_COORD(CLUB_X, CLUB_Y, CLUB_Z))

    -- The four parked cars and their models are handed to the traffic again.
    for _, handle in ipairs(state.parked) do
        cmd.MARK_CAR_AS_NO_LONGER_NEEDED(handle)
    end
    state.parked = {}
    for _, model in ipairs({ 145, 141, 139, 159 }) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    end
    if state.kept ~= nil then
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(state.kept.model)
    end
end

--[[--------------------------------------------------------------------------
    The drive to the club
--------------------------------------------------------------------------]]

--- The checkpoint loop (:LAWYER1_10343 to :LAWYER1_11234): Mercedes in the car,
--- her blip and her group membership, and the four voice lines of the ride.
---@param m missionContext
local function driveToTheClub(m)
    local merc = state.mercedes

    -- The SCM's $38, $33, $34, $39, $40 and TIMERB.
    local saidHello = false           -- $38: the first pair has played
    local audioLoaded = false         -- $33
    local audioReady = false          -- $34
    local saidBikeLines = false       -- $39
    local saidLastPair = false        -- $40
    local timerB = m:now()
    local mercMarked = false          -- 12@: her blip is up

    local function atTheClub()
        return cmd.LOCATE_CHAR_ANY_MEANS_3D(merc, CLUB_X, CLUB_Y, CLUB_Z,
                   CLUB_RADIUS[1], CLUB_RADIUS[2], CLUB_RADIUS[3], 0)
            and cmd.LOCATE_STOPPED_PLAYER_ANY_MEANS_3D(0, CLUB_X, CLUB_Y, CLUB_Z,
                   CLUB_RADIUS[1], CLUB_RADIUS[2], CLUB_RADIUS[3], 0)
    end

    while not atTheClub() do
        m:wait(0)

        if not dead(merc) then
            -- Her blip: up while the player is more than 30 metres away, and
            -- taken down again as he comes back (remove_blip 5@).
            if not cmd.LOCATE_PLAYER_ANY_MEANS_CHAR_3D(0, merc,
                MERC_NEAR[1], MERC_NEAR[2], MERC_NEAR[3], 0) then
                if not mercMarked then
                    markers.dropAbove()
                    state.mercBlip = cmd.ADD_BLIP_FOR_CHAR(merc)
                    mercMarked = true
                end
            elseif mercMarked then
                -- Player is back with her: make her follow again.
                if not cmd.IS_CHAR_IN_PLAYERS_GROUP(merc, 0) then
                    cmd.LEAVE_GROUP(merc)
                    cmd.SET_PLAYER_AS_LEADER(merc, 0)
                end
                markers.dropAbove()
                mercMarked = false
            end

            -- The ride's voice lines, played in the car one pair at a time.
            if cmd.IS_CHAR_IN_ANY_CAR(merc) then
                if not saidHello then
                    if cmd.HAS_MISSION_AUDIO_LOADED(1) then
                        cmd.PLAY_MISSION_AUDIO(1)
                        cmd.PRINT_NOW("LAW1_5", 5000, 1)
                    end
                    if cmd.HAS_MISSION_AUDIO_FINISHED(1) then
                        m:wait(500)
                        cmd.PLAY_MISSION_AUDIO(2)
                        cmd.PRINT_NOW("LAW1_6", 5000, 1)
                        saidHello = true
                        timerB = m:now()
                    end
                end

                if not dead(merc) and not cmd.IS_CHAR_ON_ANY_BIKE(merc)
                    and not saidBikeLines and saidHello and m:now() - timerB > 500 then
                    if not audioLoaded then
                        cmd.LOAD_MISSION_AUDIO(1, "LAW1_3")
                        cmd.LOAD_MISSION_AUDIO(2, "LAW1_2")
                        audioLoaded = true
                    elseif cmd.HAS_MISSION_AUDIO_LOADED(1)
                        and cmd.HAS_MISSION_AUDIO_LOADED(2) then
                        audioReady = true
                    end
                    if audioReady then
                        cmd.PLAY_MISSION_AUDIO(1)
                        cmd.PRINT_NOW("LAW1_7", 5000, 1)
                        if cmd.HAS_MISSION_AUDIO_FINISHED(1) then
                            m:wait(1000)
                            cmd.PLAY_MISSION_AUDIO(2)
                            cmd.PRINT_NOW("LAW1_8", 5000, 1)
                            audioLoaded, audioReady = false, false
                            saidBikeLines = true
                            timerB = m:now()
                        end
                    end
                end

                if not dead(merc) and not saidLastPair and saidHello
                    and m:now() - timerB > 1000 then
                    if not audioLoaded then
                        cmd.LOAD_MISSION_AUDIO(1, "LAW1_4")
                        audioLoaded = true
                    elseif cmd.HAS_MISSION_AUDIO_LOADED(1) then
                        audioReady = true
                    end
                    if audioReady and cmd.HAS_MISSION_AUDIO_FINISHED(2) then
                        m:wait(500)
                        cmd.PLAY_MISSION_AUDIO(1)
                        cmd.PRINT_NOW("LAW1_9", 5000, 1)
                        audioLoaded, audioReady = false, false
                        saidLastPair = true
                        timerB = m:now()
                    end
                end
            end
        end
    end

    -- Mercedes dying is the framework's failure check (see failReason), made
    -- after every wait above: the SCM asked it in the same places.
end

--[[--------------------------------------------------------------------------
    The club, and the way out
--------------------------------------------------------------------------]]

--- The drop-off scene (:LAWYER1_11234 to :LAWYER1_12177).
---@param m missionContext
local function dropHerOff(m)
    local merc = state.mercedes

    markers.drop()                             -- remove_blip $19
    cmd.LOAD_MISSION_AUDIO(1, "LAW1_5")
    cmd.LOAD_MISSION_AUDIO(2, "LAW1_6")
    cmd.SET_PLAYER_CONTROL(0, 0)               -- set_player_control ... False
    cmd.SWITCH_WIDESCREEN(1)                   -- switch_widescreen 1
    if not dead(merc) then
        cmd.PLAYER_LOOK_AT_CHAR_ALWAYS(0, merc) -- player_look_at_char_always
    end
    cmd.SET_MUSIC_DOES_FADE(0)                 -- set_music_does_fade 0
    playback.fade(1000, 0)                     -- do_fade 0 1000
    m:wait(1000)

    -- delete_object $1007 (the closed strip-club door) has no handle here - the
    -- object is :INITIAL's - so the closest one is hidden for the scene and put
    -- back by restoreWorld.
    cmd.SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE(
        STRIP_DOOR_X, STRIP_DOOR_Y, STRIP_DOOR_Z, STRIP_DOOR_RADIUS, STRIP_DOOR, 0)

    if not dead(merc) then
        if cmd.IS_CHAR_IN_ANY_CAR(merc) then
            cmd.CLEAR_AREA(DROP_X, DROP_Y, DROP_Z, 1.0, 1)
            cmd.WARP_CHAR_FROM_CAR_TO_COORD(merc, DROP_X, DROP_Y, DROP_Z)
            cmd.SET_CHAR_HEADING(merc, DROP_HEADING)
        else
            cmd.CLEAR_AREA(DROP_X, DROP_Y, DROP_Z, 1.0, 1)
            cmd.SET_CHAR_COORDINATES(merc, DROP_X, DROP_Y, DROP_Z)
            cmd.SET_CHAR_HEADING(merc, DROP_HEADING)
        end
    end

    m:wait(0)
    playback.fade(1000, 1)                     -- do_fade 1 1000
    cmd.SET_FIXED_CAMERA_POSITION(DROP_CAM[1], DROP_CAM[2], DROP_CAM[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(DROP_LOOK[1], DROP_LOOK[2], DROP_LOOK[3], 2)

    if not dead(merc) then
        cmd.LEAVE_GROUP(merc)
        cmd.SET_CHAR_RUNNING(merc, 0)
        cmd.SET_CHAR_OBJ_NO_OBJ(merc)
        cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(merc, DROP_WALK[1], DROP_WALK[2])
    end

    -- play_mission_audio 1 / print_now 'LAW1_10' time 5000 1
    if cmd.HAS_MISSION_AUDIO_LOADED(1) then
        cmd.PLAY_MISSION_AUDIO(1)
        cmd.PRINT_NOW("LAW1_10", 5000, 1)
    end

    local skipped = false                      -- $58
    local timerB = m:now()
    local saidGoodbye = false

    -- The walk to the club door: the SCM's loop until she is there, with the
    -- cross button skipping the scene and a ten second limit on her path.
    while not cmd.LOCATE_CHAR_ON_FOOT_2D(merc, DROP_WALK[1], DROP_WALK[2],
        DROP_WALK[3], DROP_WALK[4], 0) do
        m:wait(0)
        if not dead(merc) then
            cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(merc, DROP_WALK[1], DROP_WALK[2])
        end
        if m:now() - timerB > WALK_TIMEOUT then
            -- :LAWYER1_11726 goes straight to the pass.
            return
        end
        if cmd.IS_BUTTON_PRESSED(0, 16) then
            skipped = true
            break
        end
    end

    if not skipped then
        if not dead(merc) then
            cmd.SET_CHAR_OBJ_NO_OBJ(merc)
            cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(merc, DOOR_WALK[1], DOOR_WALK[2])
            cmd.SET_FIXED_CAMERA_POSITION(DOOR_CAM[1], DOOR_CAM[2], DOOR_CAM[3], 0.0, 0.0, 0.0)
            cmd.POINT_CAMERA_AT_POINT(DOOR_LOOK[1], DOOR_LOOK[2], DOOR_LOOK[3], 2)
        end

        timerB = m:now()
        while not cmd.LOCATE_CHAR_ON_FOOT_2D(merc, DOOR_WALK[1], DOOR_WALK[2],
            DOOR_WALK[3], DOOR_WALK[4], 0) do
            m:wait(0)
            if not dead(merc) then
                cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(merc, DOOR_WALK[1], DOOR_WALK[2])
            end
            if m:now() - timerB > WALK_TIMEOUT then
                return
            end
            if cmd.IS_BUTTON_PRESSED(0, 16) then
                skipped = true
                break
            end
            -- Her last line, once: the SCM asked "TIMERB > 500 and
            -- has_mission_audio_finished 1" every tick and played slot 2 on
            -- each answer; it is one line, so it is said once here.
            if not saidGoodbye and m:now() - timerB > 500
                and cmd.HAS_MISSION_AUDIO_FINISHED(1) then
                cmd.PLAY_MISSION_AUDIO(2)
                cmd.PRINT_NOW("LAW1_11", 2000, 1)
                saidGoodbye = true
            end
        end
    end

    if skipped then
        playback.fade(1000, 0)                 -- do_fade 0 1000
        m:wait(1000)                           -- wait 1000
        playback.fade(1000, 1)                 -- do_fade 1 1000
    end

    cmd.DELETE_CHAR(merc)                      -- delete_char $2099
    state.mercedes = nil
    playback.restoreJumpcut()                  -- restore_camera_jumpcut
    cmd.SET_MUSIC_DOES_FADE(1)                 -- set_music_does_fade 1
    cmd.CLEAR_PRINTS()                         -- clear_prints
end

--- The pass block (:LAWYER1_12177): the world the SCM left behind for the next
--- missions, the clothes pickups, and the pass itself.
---@param m missionContext
local function passTheMission(m)
    cmd.PLAYER_MADE_PROGRESS(1)                -- player_made_progress 1

    -- start_new_script @LAW2 is the story's hand-over: core/campaign.lua offers
    -- LAWYER2 once LAWYER1 is passed, and a mission must not start another one
    -- from its own teardown.

    -- set_zone_civilian_car_info: the traffic the party leaves Ocean Beach and
    -- Downtown with.
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("OCEAND1", 1, 200, 0, 200, 300, 0, 0, 100, 100, 100, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("OCEAND1", 0, 200, 0, 250, 300, 0, 0, 100, 50, 100, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("OCEAND2", 1, 200, 0, 200, 300, 0, 0, 100, 100, 100, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("OCEAND2", 0, 200, 0, 250, 300, 0, 0, 100, 50, 100, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("BEACH1", 1, 300, 0, 250, 250, 0, 0, 100, 100, 0, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("BEACH1", 0, 300, 0, 250, 250, 0, 0, 100, 0, 100, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("BEACH2", 1, 260, 0, 240, 250, 0, 0, 100, 50, 100, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("BEACH2", 0, 200, 0, 300, 300, 0, 0, 100, 0, 100, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("STREET3", 1, 300, 0, 350, 200, 0, 0, 100, 0, 50, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("STREET3", 0, 250, 0, 300, 250, 0, 0, 150, 0, 50, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("CLUB2", 1, 300, 0, 350, 200, 0, 0, 100, 0, 50, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("CLUB2", 0, 250, 0, 300, 250, 0, 0, 150, 0, 50, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("SHOP2", 1, 300, 0, 350, 200, 0, 0, 100, 0, 50, 500, 500)
    cmd.SET_ZONE_CIVILIAN_CAR_INFO("SHOP2", 0, 250, 0, 300, 250, 0, 0, 100, 0, 100, 500, 500)

    -- The two clothes pickups the SCM left in the world, and the flags the
    -- clothes script reads ($1277 = 1 for the first, $1265 = 1 for the second;
    -- that script is :CLOTH1, which this story does not run).
    cmd.CREATE_CLOTHES_PICKUP(226.4, -1265.6, 20.1, 1)   -- $1284, quantity 1
    cmd.CREATE_CLOTHES_PICKUP(97.5, -1133.6, 10.4, 2)    -- $1285, quantity 2

    cmd.CLEAR_WANTED_LEVEL(0)                  -- clear_wanted_level $player_char

    -- $passed_LAW1_The_Party = 1, the tune, 'M_PASS' with the 100 and the
    -- score: core/mission.lua's pass does all four from `money` below.
    m:passed()
end

--[[--------------------------------------------------------------------------
    The way back out

    The SCM's death-arrest cleanup (:LAWYER1_12855) and the restore every exit
    needs: control, the widescreen bars, the camera, the blips, streaming, the
    weather and the models. It is safe to run twice, so the body can call it on
    its own way out and the framework still has it for a body that failed
    part-way.
--------------------------------------------------------------------------]]

--- The mission's undo, for core/mission.lua's cleanup: control, the bars, the
--- camera, the blips, streaming, the weather and the models. Safe to run twice.
local function restoreWorld()
    markers.clearAll()

    if state.cutscene then
        cutscene.clear()
        state.cutscene = false
    end

    -- The big poly the party cutscene stands on, if a failure left it behind
    -- (the normal path deletes it with the rest of the set).
    if state.setPiece ~= nil then
        cmd.DELETE_OBJECT(state.setPiece)      -- delete_object $2101
        state.setPiece = nil
    end

    -- The player gets his game back: this is what the old conversion left
    -- behind at the club, with the bars up and no control.
    cmd.SET_PLAYER_CONTROL(0, 1)               -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                   -- switch_widescreen 0
    cmd.STOP_PLAYER_LOOKING(0)                 -- stop_player_looking
    playback.restoreJumpcut()                  -- restore_camera_jumpcut
    cmd.SET_MUSIC_DOES_FADE(1)                 -- set_music_does_fade 1

    cmd.SWITCH_RUBBISH(1)                      -- switch_rubbish 1
    cmd.SWITCH_STREAMING(1)                    -- switch_streaming 1
    cmd.SWITCH_WORLD_PROCESSING(1)             -- switch_world_processing 1
    cmd.RELEASE_WEATHER()                      -- release_weather

    cmd.CLEAR_MISSION_AUDIO(1)                 -- clear_mission_audio 1
    cmd.CLEAR_MISSION_AUDIO(2)                 -- clear_mission_audio 2

    -- unload_special_character and mark_model_as_no_longer_needed for whatever
    -- a failure left behind. The slots are the engine's own, so unloading one
    -- that is not loaded does nothing.
    for slot = 1, #PARTY_CHARS do
        cmd.UNLOAD_SPECIAL_CHARACTER(slot)
    end
    for _, model in ipairs({ 295, 296, 297, 298, 299, 105, 106,
                             YACHT_BODY, YACHT_BODY2, BIG_POLY,
                             CAR_MODEL, 11, 145, 141, 139, 159 }) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    end

    -- The strip-club door back the way it was (see dropHerOff).
    cmd.SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE(
        STRIP_DOOR_X, STRIP_DOOR_Y, STRIP_DOOR_Z, STRIP_DOOR_RADIUS, STRIP_DOOR, 1)

    state.mercedes = nil
    state.car = nil
    state.driver = nil
    state.player = nil
    state.kept = nil
end

--[[--------------------------------------------------------------------------
    The mission
--------------------------------------------------------------------------]]

---@param m missionContext
local function body(m)
    prepareOffice(m)
    playOfficeCutscene(m)
    returnToTheStreet(m)
    changeIntoTheSuit(m)
    driveToTheDocks(m)
    arriveAtTheDocks(m)
    collectMercedes(m)
    driveToTheClub(m)
    dropHerOff(m)
    passTheMission(m)
end

local the_party = {}

--- The mission, as core/mission.lua runs it. The id is the SCM's own script
--- name, so a save says the same thing it always did; the money is the SCM's
--- print_with_number_big 'M_PASS' number 100 / add_score 100.
local def = {
    id = "LAWYER1",
    title = "The Party",
    money = 100,
    body = body,
    fail = failReason,
    cleanup = restoreWorld,
}

--- Starts the mission. A story calls this from its own thread and the mission
--- runs in it; from the console (`lua run ...start()`) there is no script
--- thread to wait in, so it is given one, the way script.startMission gives a
--- file one.
function the_party.start()
    local co, isMain = coroutine.running()
    if co ~= nil and not isMain then
        mission.run(def)
        return
    end
    scheduler.start(function()
        mission.run(def)
    end, "lua:story/vice/missions/the_party", true, true)
end

return the_party
