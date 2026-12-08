-- Riot: mission 6 of the Vice City story, main.scm's :LAWYER4 block
-- (data/main.txt line 37533), written out top to bottom. Every step keeps the
-- SCM line it came from next to it, so the two can be read side by side.
--
--   local riot = require("story.vice.missions.riot")
--   riot.start()
--
-- starts it on its own; from a story, `start()` runs the mission in the
-- caller's thread instead, and story/vice/main.lua has it in its programme:
--
--   vice:mission{ id = "LAWYER4", requires = "LAWYER3", ..., start = riot.start }
--
-- The mission is a cutscene and one long fight:
--
--   * Ken's office, the LAW_4 cutscene. It is the same room The Party's LAW_1A
--     was filmed in, with Avery there as well, so the cast is CSPLAY, CSKEN and
--     CSAVERY plus the four office models. It ends the way that one did: the
--     set is put away, the player is left at the office door and the world
--     comes back.
--   * The clothes shop: the same changing scene The Party played for the suit,
--     with the PLAYER3 skin (:LAWYER4_11147). In the SCM it is one gosub called
--     from the two places the player can still be standing at the shop: on the
--     way to the riot (:LAWYER4_2433) and, while it is going on, if he walks
--     back (:LAWYER4_6851). The mission's own `$2213` makes it happen once.
--   * The riot itself, at 299.0 -314.6 11.4 (the checkpoint's own point):
--     twenty-one rioters standing in a crowd, three cops and three cars, and two
--     barrels made targettable. The crowd wakes up a few at a time as the player
--     hurts and kills them (:LAWYER4_4080), the two side cops come to life after
--     a scene at the gate, and the mission is won when the three cars are
--     destroyed.
--
-- The markers the old conversion flickered were the shop marker ($59, sprite
-- 28 over $99..$101) and the riot checkpoint ($19, at 299.0 -314.6 11.4). Both
-- ask for the radar icon and the marker in the world, and each is created once
-- here - `markers` - and taken down before the next one goes up. No wait loop
-- in this file adds a blip.
--
-- What the SCM does in this block that this build has no Lua route for, and
-- what happens instead (the mission stays playable without any of it):
--
--   * `slide_object $1778 to 304.0 -313.6 11.0` and
--     `set_object_coordinates $1778 at 298.0 -313.6 11.0`, with the
--     add_one_off_sound 3 / add_continuous_sound 2 pair around them
--     (:LAWYER4_7270, :LAWYER4_8863, and the failure path :LAWYER4_9012).
--     $1778 is :INITIAL's #ELECTRICGATE, put at 298.0 -313.6 11.0 by
--     `create_object_no_offset $1778 = init_object #ELECTRICGATE` and kept by
--     `dont_remove_object` (main.txt line 27766). :INITIAL is not part of this
--     story, so there is no handle to slide, and the two script sounds are the
--     gate's own (sound 2 is SCRIPT_SOUND_POLICE_CELL_DOOR_SLIDING_LOOP, 3 is
--     SCRIPT_SOUND_POLICE_CELL_DOOR_CLUNK): with no gate there is nothing for
--     them to follow. The scene is written out in a comment where it was.
--   * `remove_pickup $1285` (:LAWYER4_2150). $1285 is the tracksuit pickup
--     The Party's pass left at the clothes shop (97.5 -1133.6 10.4). That
--     mission created it without keeping the handle, and this build has no way
--     to ask for a pickup by its coordinates: pickups has create, remove and
--     isAnyAtCoords, and the byte code's GET_FIRST/GET_NEXT_PICKUP_COORDS
--     hand back coordinates, not handles. The pickup therefore stays where it
--     is while the scene changes the player's clothes.
--   * `create_clothes_pickup $1286 = create_clothes_pickup 3 at 364.2 1086.1
--     19.0` with `$1266 = 1`, and the `if $1265 == 1` half of the cleanup,
--     which put $1285 back. The pickup is created, as the SCM created it, but
--     the two flags belong to the clothes scripts :CLOTH1 and :CLOTH2, which
--     this story does not run.
--   * `start_new_script @CLOTH2` and `start_new_script @SER1`, and the radar
--     work around them (`remove_blip $223`, `remove_blip $243`,
--     `add_sprite_blip_for_contact_point $243 = create_icon_marker_and_sphere
--     $421 at $465 $466 $467`). The hand-over to the next contact point is the
--     story's: core/campaign.lua puts the point of whatever mission is on
--     offer up and a mission must not start another one from its own teardown.

local mission = require("core.mission")
local cutscene = require("core.cutscene")

--[[--------------------------------------------------------------------------
    The office, and LAW_4
--------------------------------------------------------------------------]]

-- The cutscene's own set, and where the player is left standing: the door of
-- Ken's office, which is the mission's own contact point. Both are used as the
-- SCM gives them.
local OFFICE_SCENE_X, OFFICE_SCENE_Y, OFFICE_SCENE_Z = 140.6, -1367.4, 13.1
local OFFICE_DOOR_X, OFFICE_DOOR_Y, OFFICE_DOOR_Z = 119.0, -826.8, 9.8
local OFFICE_DOOR_HEADING = 60.0
local OFFICE_SCENE_RADIUS = 0.5

local OFFICE_CUTSCENE = "LAW_4"
local OFFICE_OFFSET = { 141.441, -1366.722, 12.163 }

-- load_mission_audio 'MONO_8' as 1: the cutscene's own track, played after the
-- fade when the player did not skip it.
local OFFICE_AUDIO = { slot = 1, key = "MONO_8" }

local OFFICE_CHARS = {
    { 1, "CSPLAY" },                      -- Tommy, in his cutscene clothes
    { 2, "CSKEN" },                       -- Ken
    { 3, "CSAVERY" },                     -- Avery, who is the lawyer here
}
local OFFICE_MODELS = {
    { 295, "LWCHARA" },                   -- the two clients
    { 296, "LWCHARB" },
    { 297, "LCFAN" },                     -- the office fan
    { 298, "LAWDOOR" },                   -- the office door
}

-- The cast in the order the SCM created it, with the animation each object
-- plays. The fan turns all through the scene, so its animation loops.
local OFFICE_CAST = {
    { 109, "CSPLAY" },
    { 110, "CSKEN" },
    { 111, "CSAVERY" },
    { 295, "LWCHARA" },
    { 296, "LWCHARB" },
    { 297, "LCFAN", true },
    { 298, "LAWDOOR" },
}

-- The lines, each at the millisecond the SCM waited for: LAW4_A at 45, then
-- LAW4_B at 4210, and so on to LAW4_R at 57286.
local OFFICE_LINES = {
    { 45, "LAW4_A" },
    { 4210, "LAW4_B" },
    { 7190, "LAW4_C" },
    { 8052, "LAW4_D" },
    { 9403, "LAW4_E" },
    { 13088, "LAW4_F" },
    { 15052, "LAW4_G" },
    { 19432, "LAW4_H" },
    { 23825, "LAW4_I" },
    { 26892, "LAW4_J" },
    { 32978, "LAW4_K" },
    { 34995, "LAW4_L" },
    { 40136, "LAW4_M" },
    { 46049, "LAW4_N" },
    { 48481, "LAW4_O" },
    { 52177, "LAW4_P" },
    { 56220, "LAW4_Q" },
    { 57286, "LAW4_R" },
}

-- The clock reads of the SCM's last waits: the fade out begins at 60052 and
-- the subtitles are emptied at 61052.
local OFFICE_FADE_OUT_AT = 60052
local OFFICE_CLEAR_LINES_AT = 61052

--[[--------------------------------------------------------------------------
    The clothes shop, and the clothes the riot is fought in
--------------------------------------------------------------------------]]

-- $99..$101: the shop The Party sent the player to for the suit, which this
-- mission marks again ($59, sprite 28) and swaps the clothes at (gosub
-- :LAWYER4_11147). The scene is the same one, shot from the same two cameras;
-- only the skin is the mission's own.
local SHOP_X, SHOP_Y, SHOP_Z = 95.4, -1135.5, 9.4
local SHOP_SPRITE = 28
local SHOP_CHECK = { 1.2, 1.2, 3.0 }

local GEAR_WALK = { 96.4, -1136.7 }
local GEAR_SPOT = { 94.9, -1135.0, 9.4, 57.9 }        -- x, y, z, heading
local GEAR_CAM = { 91.813, -1131.116, 17.251 }
local GEAR_LOOK = { 92.39, -1131.74, 16.724 }
local GEAR_CAM_2 = { 94.027, -1134.1331, 10.002 }
local GEAR_LOOK_2 = { 94.724, -1134.8199, 9.797 }
local GEAR_LOOK_3 = { 94.656, -1134.754, 10.469 }
local GEAR_SKIN = "PLAYER3"
local GEAR_WAIT = 5000

-- load_special_character 4 'SPANDXA' / 5 'SPANDXB': the two the mission loads
-- with the riot's models. The SCM never plays them in a cutscene, and the
-- cleanup unloads them all the same.
local GEAR_CHARS = {
    { 4, "SPANDXA" },
    { 5, "SPANDXB" },
}

-- print_now 'LAW1_1' time 10000 1: the shop instruction The Party used, said
-- again when this mission puts the marker up.
local SHOP_TEXT = "LAW1_1"

--[[--------------------------------------------------------------------------
    The riot
--------------------------------------------------------------------------]]

-- $19: the checkpoint at the riot, and the two boxes the SCM asked about
-- around it: the approach (70 x 70 x 30, where the crowd is created) and the
-- close one (20 x 20 x 10, where the crowd talks and the last line is said).
local RIOT_X, RIOT_Y, RIOT_Z = 299.0, -314.6, 11.4
local RIOT_APPROACH = { 70.0, 70.0, 30.0 }
local RIOT_NEAR = { 20.0, 20.0, 10.0 }

-- is_player_in_area_3d $player_char 0 315.9 -313.0 9.0 282.4 -297.7 15.0: the
-- box the two help texts are shown in, before the cops turn on the player.
local GATE_BOX = { 315.9, -313.0, 9.0, 282.4, -297.7, 15.0 }

-- The twenty-one rioters ($2177..$2197): ped type 4, models 112 and 113 in the
-- SCM's order, personality 16, held in wait state 29 for as long as the wait
-- state takes. Only x and y vary; every one of them stands at z 10.9.
local RIOTER_TYPE = 4
local RIOTER_PERSONALITY = 16
local RIOTER_WAIT_STATE = 29
local RIOTER_WAIT_TIME = 99999999
local RIOTER_Z = 10.9
local RIOTERS = {
    { 112, 304.7, -316.8 },               -- $2177
    { 113, 302.8, -318.8 },               -- $2178
    { 112, 301.6, -316.7 },               -- $2179
    { 113, 299.8, -318.2 },               -- $2180
    { 112, 300.9, -321.6 },               -- $2181
    { 113, 299.0, -322.1 },               -- $2182
    { 112, 295.0, -320.7 },               -- $2183
    { 113, 293.5, -317.8 },               -- $2184
    { 112, 296.2, -325.3 },               -- $2185
    { 113, 299.3, -329.3 },               -- $2186
    { 112, 303.8, -329.7 },               -- $2187
    { 113, 308.5, -328.4 },               -- $2188
    { 112, 310.2, -324.2 },               -- $2189
    { 113, 305.6, -322.2 },               -- $2190
    { 112, 300.0, -317.5 },               -- $2191
    { 113, 294.9, -317.6 },               -- $2192
    { 112, 291.0, -320.0 },               -- $2193
    { 113, 293.0, -324.8 },               -- $2194
    { 112, 291.6, -317.2 },               -- $2195
    { 113, 301.1, -324.0 },               -- $2196
    { 112, 297.6, -327.649 },             -- $2197
}

-- :LAWYER4_10873, the half of the crowd gosub 9987 sends at the player when
-- there are no riot clothes on him: $2177, $2179 and the odd ones up to $2195.
-- $2197 is left out, which is how the SCM has it.
local CROWD_ATTACKERS = { 1, 3, 5, 7, 9, 11, 13, 15, 17, 19 }

-- The three cops ($2208..$2210): ped type 5, model 91. The first two stand
-- together with nothing but their pistols, and come to life in the gate scene;
-- the third stands on his own to the north with 70 health and the bigger
-- weapon, and is held in place until the help texts are done.
local COP_MODEL = 91
local COP_TYPE = 5
local COP_PERSONALITY = 16
local COP_Z = 10.9
local COPS = {
    { x = 301.2, y = -311.5, heading = 180.0, health = nil, weapon = 4, ammo = 0 },
    { x = 303.2, y = -311.5, heading = 180.0, health = nil, weapon = 4, ammo = 0 },
    { x = 304.0, y = -298.7, heading = 180.0, health = 70, weapon = 17, ammo = 300 },
}

-- The three cars the SCM creates at the riot ($2201..$2203), model 213. The
-- mission is won when all three are dead.
local CAR_MODEL = 213
local CAR_Z = 11.9
local CARS = {
    { 286.7, -302.1, 270.0 },             -- x, y, heading
    { 312.2, -304.7, 90.0 },
    { 312.2, -300.7, 90.0 },
}

-- #BARREL4, by its object-table slot (-114), the two the SCM makes targettable
-- so the player can shoot them out of the way ($2207 and $2200).
local BARREL = -114
local BARREL_Z = 10.9
local BARRELS = {
    { 309.3, -298.6 },
    { 284.3, -312.4 },
}

-- $2199: set_riot_intensity $2199 at the start of the fight. Every rioter that
-- goes down takes six off it (:LAWYER4_11734), and it is set to 0 outright
-- after fifteen (:LAWYER4_6719).
local RIOT_INTENSITY = 127
local RIOT_INTENSITY_STEP = 6
local RIOT_DEAD_FOR_CALM = 14

-- create_weapon_pickup 274 3 ammo 17 at ...: what each of the two side cops
-- leaves behind.
local COP_PICKUP_MODEL = 274
local COP_PICKUP_TYPE = 3
local COP_PICKUP_AMMO = 17

-- The scene at the gate, and the line the crowd gets once it has turned: the
-- camera is set on the two cops, mission audio slot 1 is LAW4_10, and the
-- subtitle is LAW4_5 for two seconds. The line the crowd says after it is
-- LAW4_14 for eight.
local GATE_CAM = { 303.649, -309.1, 13.43 }
local GATE_LOOK = { 303.292, -309.982, 13.122 }
local GATE_AUDIO = { slot = 1, key = "LAW4_10" }
local GATE_TEXT = "LAW4_5"
local GATE_TEXT_TIME = 2000
local GATE_SCENE_DELAY = 2000

-- The camera and help the player gets when he walks into the gate box, and the
-- control help that follows it: HELP38 then HELP39 for 2500 and 3500 ms, and
-- HELP58 or HELP59 depending on whether a pad is in his hands.
local HELP_CAM = { 301.571, -303.655, 15.242 }
local HELP_LOOK = { 302.286, -303.089, 14.833 }
local HELP_TEXTS = { "HELP38", "HELP39" }
local HELP_WINDOWS = { 2500, 3500 }
local HELP_PAD_MODE = 3
local HELP_PAD = "HELP58"
local HELP_KEYS = "HELP59"

-- The last line the mission says to the player, once he is at the riot.
local ARRIVAL_TEXT = "LAW4_13"
local ARRIVAL_TIME = 8000

-- print_now 'LAW4_14' time 8000 1, said when the crowd turns.
local CROWD_TEXT = "LAW4_14"
local CROWD_TEXT_TIME = 8000

-- The two pairs of lines the crowd says while it is still hesitating
-- (:LAWYER4_7645 and :LAWYER4_7915). Each pair is a slot 1 and a slot 2, the
-- millisecond after the SCM's TIMERB the pair starts and the second line
-- follows, and the subtitle each line puts up with its length.
local CROWD_PAIRS = {
    {
        keys = { "LAW4_1A", "LAW4_1B" },
        first = { "LAW4_1", 3000 },
        second = { "LAW4_2", 3000 },
        startAt = 6000,
        answerAt = 19000,
    },
    {
        keys = { "LAW4_1C", "LAW4_1D" },
        first = { "LAW4_3", 2000 },
        second = { "LAW4_4", 2000 },
        startAt = 10000,
        answerAt = 23000,
    },
}

--[[--------------------------------------------------------------------------
    The mission's own state
--------------------------------------------------------------------------]]

-- The SCM's globals and locals: $33/$34/$38/$39 (the crowd's lines), $58 (the
-- cutscene skip), $2198 (how many rioters are down), $2199 (the intensity),
-- $2204 (the intensity has been set to 0), $2205 (the crowd turned), $2206
-- (the gate scene played), $2211 (the arrival line was said), $2212 (how many
-- rioters have turned on their own), $2213 (the clothes scene played), $2222
-- (the help texts were shown), $2223/$2224 (the two pickups), $2225..$2245 and
-- $2246/$2247 (the "already counted" flags), and TIMERB.
local state = {}

--- A fresh state for a fresh run. The SCM zeroes all of these at :LAWYER4_36.
local function resetState()
    state = {
        player = nil,
        cutscene = false,
        intensity = RIOT_INTENSITY,
        rioters = {},
        cops = {},
        cars = {},
        barrels = {},
        pickups = {},
        copPickupTaken = {},      -- $2246 / $2247
        deadCount = 0,            -- $2198
        turnedCount = 0,          -- $2212
        crowdTurned = false,      -- $2205
        gateSceneDone = false,    -- $2206
        gateHelpDone = false,     -- $2222
        intensityZeroed = false,  -- $2204
        gearChanged = false,      -- $2213
        arrivalSaid = false,      -- $2211
        saidPair1 = false,        -- $38
        saidPair2 = false,        -- $39
        pairLoaded = false,       -- $33
        pairReady = false,        -- $34
        pairPlaying = false,
        timerB = 0,               -- TIMERB
    }
end

resetState()

local markers = {
    shop = nil,            -- $59, the sprite marker over the clothes shop
    checkpoint = nil,      -- $19, the checkpoint at the riot
    cars = {},             -- $2214..$2216, above the three cars
}

--- Takes a blip off the map if it is still there.
---@param handle integer|nil
---@return nil
local function dropBlip(handle)
    if handle ~= nil then
        cmd.REMOVE_BLIP(handle)
    end
    return nil
end

--- remove_blip $59: the shop marker.
function markers.dropShop()
    markers.shop = dropBlip(markers.shop)
end

--- remove_blip $19: the checkpoint.
function markers.dropCheckpoint()
    markers.checkpoint = dropBlip(markers.checkpoint)
end

--- remove_blip $2214 / $2215 / $2216: the blips above the cars.
function markers.dropCars()
    for i = 1, #CARS do
        markers.cars[i] = dropBlip(markers.cars[i])
    end
end

--- Every blip this mission owns.
function markers.dropAll()
    markers.dropShop()
    markers.dropCheckpoint()
    markers.dropCars()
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

--- LOCATE_PLAYER_ANY_MEANS_3D with the closing flag off, which is what the
--- SCM's trailing 0 in every one of these calls asked for.
---@param x number
---@param y number
---@param z number
---@param rx number
---@param ry number
---@param rz number
---@return boolean
local function playerAnyMeans(x, y, z, rx, ry, rz)
    return cmd.LOCATE_PLAYER_ANY_MEANS_3D(0, x, y, z, rx, ry, rz, 0) == true
end

--- LOCATE_PLAYER_ON_FOOT_3D, the same way.
---@param x number
---@param y number
---@param z number
---@param rx number
---@param ry number
---@param rz number
---@return boolean
local function playerOnFoot(x, y, z, rx, ry, rz)
    return cmd.LOCATE_PLAYER_ON_FOOT_3D(0, x, y, z, rx, ry, rz, 0) == true
end

--- IS_PLAYER_IN_AREA_3D: the box test with the corners as the SCM wrote them,
--- sorted the way the opcode sorted them, on the player's own position (the
--- car's while he is in one, which is what the opcode read).
---@param box number[] { x1, y1, z1, x2, y2, z2 }
---@return boolean
local function playerInBox(box)
    local x1, y1, z1, x2, y2, z2 = box[1], box[2], box[3], box[4], box[5], box[6]
    local px, py, pz = cmd.GET_PLAYER_COORDINATES(0)
    return px >= math.min(x1, x2) and px <= math.max(x1, x2)
        and py >= math.min(y1, y2) and py <= math.max(y1, y2)
        and pz >= math.min(z1, z2) and pz <= math.max(z1, z2)
end

--- Timerb's "time since it was last set to 0", in milliseconds.
---@param m missionContext
---@return integer
local function sinceTimerB(m)
    return m:now() - state.timerB
end

--- MAIN.SCM's `if not is_char_dead`: the player ped and every character the
--- mission made are asked the same way.
---@param handle integer
---@return boolean
local function dead(handle)
    return cmd.IS_CHAR_DEAD(handle)
end

--[[--------------------------------------------------------------------------
    The office, the cutscene, and the way back to the street
--------------------------------------------------------------------------]]

--- The block's opening (:LAWYER4_36 to :LAWYER4_784): the text, the cast and
--- the set, with the player put back in his street clothes.
---@param m missionContext
local function prepareOffice(m)
    cmd.SCRIPT_NAME("LAWYER4")                                -- script_name 'LAWYER4'
    m:wait(0)                                                 -- wait 0
    cmd.LOAD_MISSION_TEXT("LAWYER4")                          -- load_mission_text 'LAWYER4'
    cmd.SET_SHORTCUT_DROPOFF_POINT_FOR_MISSION(110.6, -824.2, 9.6, 327.9)
    cmd.CLEAR_HELP()                                          -- clear_help
    -- The SCM then zeroes $33..$42, $2198..$2247 and the locals 0@..15@. They
    -- are this file's state and start at their zero value; resetState has done
    -- the same for a second run through start().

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

    cmd.SET_AREA_VISIBLE(6)                                   -- set_area_visible 6
    cmd.LOAD_MISSION_AUDIO(OFFICE_AUDIO.slot, OFFICE_AUDIO.key)  -- 'MONO_8' as 1
    for _, char in ipairs(OFFICE_CHARS) do
        cmd.LOAD_SPECIAL_CHARACTER(char[1], char[2])
    end
    for _, model in ipairs(OFFICE_MODELS) do
        cmd.LOAD_SPECIAL_MODEL(model[1], model[2])
    end
    cmd.LOAD_ALL_MODELS_NOW()                                 -- load_all_models_now

    -- The SCM waited in two groups (:LAWYER4_708 and _757); one wait for
    -- everything is the same.
    waitForChars(m, OFFICE_CHARS)
    waitForModels(m, { 295, 296, 297, 298 })

    cmd.LOAD_SCENE(OFFICE_SCENE_X, OFFICE_SCENE_Y, OFFICE_SCENE_Z)
end

--- The LAW_4 cutscene and the way out of it (:LAWYER4_784 to :LAWYER4_2150).
---@param m missionContext
local function playOfficeCutscene(m)
    buildCutscene(OFFICE_CUTSCENE, OFFICE_OFFSET, OFFICE_CAST)

    -- clear_area 1 / set_player_coordinates / set_player_heading: the player is
    -- taken to the office door, which is where the cutscene is staged.
    cmd.CLEAR_AREA(OFFICE_DOOR_X, OFFICE_DOOR_Y, OFFICE_DOOR_Z,
        OFFICE_SCENE_RADIUS, 1)
    cmd.SET_PLAYER_COORDINATES(0, OFFICE_DOOR_X, OFFICE_DOOR_Y, OFFICE_DOOR_Z)
    cmd.SET_PLAYER_HEADING(0, OFFICE_DOOR_HEADING)

    playback.fade(1500, 1)                    -- do_fade 1 1500
    cmd.SWITCH_RUBBISH(0)                     -- switch_rubbish 0
    cmd.SWITCH_STREAMING(1)                   -- switch_streaming 1
    cutscene.start()                          -- start_cutscene

    sayLines(OFFICE_LINES)
    cutscene.untilTime(OFFICE_FADE_OUT_AT)    -- :LAWYER4_1980, 60052
    playback.fade(1500, 0)                    -- do_fade 0 1500
    cutscene.untilTime(OFFICE_CLEAR_LINES_AT) -- :LAWYER4_2024, 61052
    cutscene.clearPrints()                    -- clear_prints
    m:wait(1000)                              -- wait 1000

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

--- The street again (:LAWYER4_2150 to :LAWYER4_2388): the set put away, the
--- shop marker and the checkpoint up, and the riot's cast asked for.
---@param m missionContext
local function returnToTheStreet(m)
    cmd.SWITCH_RUBBISH(1)                     -- switch_rubbish 1
    cutscene.clear()                          -- clear_cutscene
    state.cutscene = false
    cmd.SET_CAMERA_IN_FRONT_OF_PLAYER()       -- set_camera_in_front_of_player
    for _, char in ipairs(OFFICE_CHARS) do
        cmd.UNLOAD_SPECIAL_CHARACTER(char[1])
    end
    for _, model in ipairs(OFFICE_MODELS) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model[1])
    end
    cmd.SET_AREA_VISIBLE(0)                   -- set_area_visible 0
    cmd.LOAD_SCENE(117.1, -825.6, 9.8)        -- load_scene 117.1 -825.6 9.8
    m:wait(500)                               -- wait 500
    playback.fade(1500, 1)                    -- do_fade 1 1500

    -- remove_pickup $1285: the tracksuit pickup The Party left at the shop (see
    -- the note at the top of this file - there is no handle to name it by).

    cmd.SET_PLAYER_MOOD(0, 1, 60000)          -- set_player_mood ... mood 1 60000
    cmd.PRINT_NOW(SHOP_TEXT, 10000, 1)        -- print_now 'LAW1_1' time 10000 1

    -- add_sprite_blip_for_coord $59 = create_marker 28 at $99 $100 $101
    markers.dropShop()
    markers.shop = cmd.ADD_SPRITE_BLIP_FOR_COORD(SHOP_X, SHOP_Y, SHOP_Z, SHOP_SPRITE)

    -- add_blip_for_coord $19 = create_checkpoint_at 299.0 -314.6 11.4
    markers.dropCheckpoint()
    markers.checkpoint = cmd.ADD_BLIP_FOR_COORD(RIOT_X, RIOT_Y, RIOT_Z)

    -- request_model 213 / load_special_character 4 'SPANDXA' / 5 'SPANDXB' /
    -- request_model 262, 91, #BARREL4, 274 / request_animation 'RIOT'. The two
    -- special characters are loaded and unloaded without ever being a cutscene
    -- object, which is how the SCM has them.
    cmd.REQUEST_MODEL(CAR_MODEL)
    for _, char in ipairs(GEAR_CHARS) do
        cmd.LOAD_SPECIAL_CHARACTER(char[1], char[2])
    end
    cmd.REQUEST_MODEL(262)
    cmd.REQUEST_MODEL(COP_MODEL)
    cmd.REQUEST_MODEL(BARREL)
    cmd.REQUEST_MODEL(COP_PICKUP_MODEL)
    cmd.REQUEST_ANIMATION("RIOT")

    waitForChars(m, GEAR_CHARS)
    m:waitUntil(function() return cmd.HAS_ANIMATION_LOADED("RIOT") end)
    waitForModels(m, { CAR_MODEL, 262, COP_MODEL, BARREL, COP_PICKUP_MODEL })
end

--[[--------------------------------------------------------------------------
    The clothes shop, on the way to the riot
--------------------------------------------------------------------------]]

--- gosub @LAWYER4_11147: the changing scene at the shop, in the PLAYER3
--- clothes. It takes the player off the street, walks him to the door, swaps
--- the skin behind a fade and shows him the result, with the cross button
--- ending the last shot. $2213 says it has happened.
---@param m missionContext
local function changeIntoRiotGear(m)
    local player = state.player

    cmd.SET_PLAYER_CONTROL(0, 0)               -- set_player_control ... False
    cmd.SWITCH_WIDESCREEN(1)                   -- switch_widescreen 1
    cmd.SET_FIXED_CAMERA_POSITION(GEAR_CAM[1], GEAR_CAM[2], GEAR_CAM[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(GEAR_LOOK[1], GEAR_LOOK[2], GEAR_LOOK[3], 2)
    cmd.SET_CHAR_OBJ_GOTO_COORD_ON_FOOT(player, GEAR_WALK[1], GEAR_WALK[2])
    m:wait(1300)                               -- wait 1300
    playback.fade(1000, 0)                     -- do_fade 0 1000
    waitForFade(m)

    -- if is_wanted_level_greater $player_char wanted_level > 2: clear.
    if cmd.IS_WANTED_LEVEL_GREATER(0, 2) then
        cmd.CLEAR_WANTED_LEVEL(0)
    end

    -- undress_char $player_actor skin_to 'PLAYER3' / load_all_models_now /
    -- dress_char: the riot clothes go on.
    if not dead(player) then
        cmd.UNDRESS_CHAR(player, GEAR_SKIN)
        cmd.LOAD_ALL_MODELS_NOW()
        if not dead(player) then
            cmd.DRESS_CHAR(player)
        end
    end

    cmd.CLEAR_AREA(GEAR_SPOT[1], GEAR_SPOT[2], GEAR_SPOT[3], 1.0, 0)
    cmd.SET_CHAR_OBJ_NO_OBJ(player)
    cmd.SET_PLAYER_COORDINATES(0, GEAR_SPOT[1], GEAR_SPOT[2], GEAR_SPOT[3])
    cmd.SET_PLAYER_HEADING(0, GEAR_SPOT[4])
    cmd.SET_CURRENT_PLAYER_WEAPON(0, 0)        -- set_current_player_weapon ... 0

    playback.fade(1500, 1)                     -- do_fade 1 1500
    cmd.SET_FIXED_CAMERA_POSITION(GEAR_CAM_2[1], GEAR_CAM_2[2], GEAR_CAM_2[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(GEAR_LOOK_2[1], GEAR_LOOK_2[2], GEAR_LOOK_2[3], 2)
    m:wait(1000)                               -- wait 1000
    cmd.SET_INTERPOLATION_PARAMETERS(5.0, 3000)
    cmd.SET_FIXED_CAMERA_POSITION(GEAR_CAM_2[1], GEAR_CAM_2[2], GEAR_CAM_2[3], 0.0, 0.0, 0.0)
    cmd.POINT_CAMERA_AT_POINT(GEAR_LOOK_3[1], GEAR_LOOK_3[2], GEAR_LOOK_3[3], 1)

    -- The SCM's TIMERB window: up to five seconds, or the cross button.
    local skipped = false                      -- $58
    local started = m:now()
    while m:now() - started <= GEAR_WAIT do
        m:wait(0)
        if cmd.IS_BUTTON_PRESSED(0, 16) then
            skipped = true
            break
        end
    end

    if skipped then
        playback.fade(1000, 0)                 -- do_fade 0 1000
        m:wait(1000)                           -- wait 1000
        playback.fade(1000, 1)                 -- do_fade 1 1000
    end

    cmd.STOP_PLAYER_LOOKING(0)                 -- stop_player_looking $player_char
    cmd.SET_CAMERA_IN_FRONT_OF_PLAYER()
    playback.restoreJumpcut()                  -- restore_camera_jumpcut
    cmd.SET_PLAYER_CONTROL(0, 1)               -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                   -- switch_widescreen 0
    cmd.SET_CHAR_OBJ_NO_OBJ(player)
    markers.dropShop()                         -- remove_blip $59
    state.gearChanged = true                   -- $2213 = 1
end

--- The approach (:LAWYER4_2433 to :LAWYER4_2559): wait until the player is
--- within 70 x 70 x 30 of the checkpoint, and change his clothes if he walks
--- into the shop on the way.
---@param m missionContext
local function approachTheRiot(m)
    while not playerAnyMeans(RIOT_X, RIOT_Y, RIOT_Z,
        RIOT_APPROACH[1], RIOT_APPROACH[2], RIOT_APPROACH[3]) do
        m:wait(0)
        if not state.gearChanged
            and playerOnFoot(SHOP_X, SHOP_Y, SHOP_Z,
                SHOP_CHECK[1], SHOP_CHECK[2], SHOP_CHECK[3]) then
            changeIntoRiotGear(m)
        end
    end
end

--[[--------------------------------------------------------------------------
    The riot itself
--------------------------------------------------------------------------]]

--- The set (:LAWYER4_2559 to :LAWYER4_4080): the intensity, the twenty-one
--- rioters, the three cops, the three cars and the two barrels.
---@param m missionContext
local function setTheRiotUp(m)
    cmd.SET_RIOT_INTENSITY(state.intensity)    -- set_riot_intensity $2199

    state.rioters = {}
    for i, rioter in ipairs(RIOTERS) do
        local model, x, y = rioter[1], rioter[2], rioter[3]
        local handle = cmd.CREATE_CHAR(RIOTER_TYPE, model, x, y, RIOTER_Z)
        cmd.CLEAR_CHAR_THREAT_SEARCH(handle)
        cmd.SET_CHAR_PERSONALITY(handle, RIOTER_PERSONALITY)
        cmd.SET_CHAR_ONLY_DAMAGED_BY_PLAYER(handle, 1)
        cmd.SET_CHAR_WAIT_STATE(handle, RIOTER_WAIT_STATE, RIOTER_WAIT_TIME)
        state.rioters[i] = { handle = handle, turned = false, counted = false }
    end

    state.cops = {}
    for i, cop in ipairs(COPS) do
        local handle = cmd.CREATE_CHAR(COP_TYPE, COP_MODEL, cop.x, cop.y, COP_Z)
        cmd.CLEAR_CHAR_THREAT_SEARCH(handle)
        cmd.SET_CHAR_PERSONALITY(handle, COP_PERSONALITY)
        cmd.SET_CHAR_HEADING(handle, cop.heading)
        cmd.SET_CHAR_ONLY_DAMAGED_BY_PLAYER(handle, 1)
        if cop.health ~= nil then
            cmd.SET_CHAR_HEALTH(handle, cop.health)
        end
        cmd.GIVE_WEAPON_TO_CHAR(handle, cop.weapon, cop.ammo)
        if i == 3 then
            -- set_char_stay_in_same_place $2210 ... 1, until the help texts
            cmd.SET_CHAR_STAY_IN_SAME_PLACE(handle, 1)
        end
        state.cops[i] = handle
    end

    state.cars = {}
    for i, car in ipairs(CARS) do
        local handle = cmd.CREATE_CAR(CAR_MODEL, car[1], car[2], CAR_Z)
        cmd.SET_CAR_HEADING(handle, car[3])
        state.cars[i] = handle
    end

    state.barrels = {}
    for i, barrel in ipairs(BARRELS) do
        local handle = cmd.CREATE_OBJECT(BARREL, barrel[1], barrel[2], BARREL_Z)
        cmd.MAKE_OBJECT_TARGETTABLE(handle)    -- make_object_targettable
        state.barrels[i] = handle
    end

    state.timerB = m:now()                     -- TIMERB = 0
end

--- gosub @LAWYER4_11734: every rioter that goes down makes the crowd quieter
--- by six, until it has been set to 0 outright.
local function calmTheCrowdDown()
    if not state.intensityZeroed then
        state.intensity = state.intensity - RIOT_INTENSITY_STEP
        cmd.SET_RIOT_INTENSITY(state.intensity)
    end
end

--- gosub @LAWYER4_9987: the whole crowd turns, and - if the player never
--- changed clothes - half of it is sent at him. $2205 and TIMERB follow.
---@param m missionContext
local function turnTheCrowd(m)
    m:wait(0)                                  -- wait 0

    for _, rioter in ipairs(state.rioters) do
        if not dead(rioter.handle) then
            cmd.CLEAR_CHAR_WAIT_STATE(rioter.handle)
            cmd.SET_CHAR_PERSONALITY(rioter.handle, 30)
            cmd.SET_CHAR_THREAT_SEARCH(rioter.handle, 16)
            cmd.SET_CHAR_THREAT_SEARCH(rioter.handle, 1)
        end
    end

    -- if $2213 == 0: half the crowd is told to kill the player ($2177 and the
    -- odd ones up to $2195).
    if not state.gearChanged then
        for _, index in ipairs(CROWD_ATTACKERS) do
            local handle = state.rioters[index].handle
            if not dead(handle) then
                cmd.SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT(handle, 0)
            end
        end
    end

    state.crowdTurned = true                   -- $2205 = 1
    state.timerB = m:now()                     -- TIMERB = 0
end

--- The scene at the gate (:LAWYER4_7055 to :LAWYER4_7638), played once: the
--- two side cops come to life, the cars get their blips and the crowd is told
--- the score. If both side cops are already down, the camera and the line are
--- skipped and the rest happens anyway, which is what the SCM's two branches do.
---@param m missionContext
local function showTheGateScene(m)
    local copsUp = not dead(state.cops[1]) or not dead(state.cops[2])

    if copsUp then
        cmd.SET_PLAYER_CONTROL(0, 0)           -- set_player_control ... False
        cmd.SWITCH_WIDESCREEN(1)               -- switch_widescreen 1
        cmd.LOAD_MISSION_AUDIO(GATE_AUDIO.slot, GATE_AUDIO.key)  -- 'LAW4_10' as 1
        cmd.SET_FIXED_CAMERA_POSITION(GATE_CAM[1], GATE_CAM[2], GATE_CAM[3], 0.0, 0.0, 0.0)
        cmd.POINT_CAMERA_AT_POINT(GATE_LOOK[1], GATE_LOOK[2], GATE_LOOK[3], 2)
        m:wait(500)                            -- wait 500
        -- :LAWYER4_7210: wait for the line to be in memory, then play it.
        m:waitUntil(function()
            return cmd.HAS_MISSION_AUDIO_LOADED(GATE_AUDIO.slot)
        end)
        if cmd.HAS_MISSION_AUDIO_LOADED(GATE_AUDIO.slot) then
            cmd.PLAY_MISSION_AUDIO(GATE_AUDIO.slot)
            cmd.PRINT_NOW(GATE_TEXT, GATE_TEXT_TIME, 1)
        end
    end

    -- remove_blip $19 / remove_blip $59: the checkpoint and the shop marker.
    markers.dropCheckpoint()
    markers.dropShop()

    -- add_blip_for_car $2214 / $2215 / $2216, one for each car still standing.
    for i, car in ipairs(state.cars) do
        if not cmd.IS_CAR_DEAD(car) then
            markers.cars[i] = cmd.ADD_BLIP_FOR_CAR(car)
        end
    end

    -- :LAWYER4_7352 to :LAWYER4_7452: the electric gate. $1778 is :INITIAL's
    -- #ELECTRICGATE (see the note at the top): no handle, no slide, so the two
    -- script sounds - the sliding loop and its clunk - have nothing to follow
    -- and are left out.
    --
    --   add_one_off_sound 3 at 298.0 -313.6 11.0
    --   add_continuous_sound $12 = create_sound 2 at 298.0 -313.6 11.0
    --   while not slide_object $1778 to 304.0 -313.6 11.0 speed 0.1 0.1 ...
    --     wait 0
    --   remove_sound $12
    --   add_one_off_sound 3 at 304.0 -313.6 11.0

    for i = 1, 2 do
        local cop = state.cops[i]
        if not dead(cop) then
            cmd.SET_CHAR_PERSONALITY(cop, 30)
            cmd.SET_CHAR_THREAT_SEARCH(cop, 16)
            cmd.SET_CHAR_THREAT_SEARCH(cop, 1)
        end
    end
    local marksman = state.cops[3]
    if not dead(marksman) then
        cmd.SET_CHAR_THREAT_SEARCH(marksman, 1)
        cmd.SET_CHAR_ACCURACY(marksman, 10)
    end

    -- if or not is_char_dead $2208 ... $2209: the camera only comes back for a
    -- player it was taken from.
    if not dead(state.cops[1]) or not dead(state.cops[2]) then
        cmd.SET_PLAYER_CONTROL(0, 1)           -- set_player_control ... True
        cmd.SWITCH_WIDESCREEN(0)               -- switch_widescreen 0
        playback.restoreJumpcut()              -- restore_camera_jumpcut
        cmd.SET_CAMERA_BEHIND_PLAYER()         -- set_camera_behind_player
    end

    cmd.PRINT_NOW(CROWD_TEXT, CROWD_TEXT_TIME, 1)  -- print_now 'LAW4_14' 8000
    state.gateSceneDone = true                 -- $2206 = 1
end

--- The SCM's two TIMERA windows (:LAWYER4_8306 and :LAWYER4_8431): the help
--- text stays up for `ms`, and the cross button ends it early - on the frame it
--- is let go, or when the window runs out while it is still held.
---@param m missionContext
---@param ms integer
local function helpWindow(m, ms)
    local started = m:now()
    while m:now() - started <= ms do
        m:wait(0)
        if cmd.IS_BUTTON_PRESSED(0, 16) then
            while cmd.IS_BUTTON_PRESSED(0, 16) and m:now() - started <= ms do
                m:wait(0)
            end
            return
        end
    end
end

--- :LAWYER4_8144 to :LAWYER4_8747: the two help texts, and the cops turning on
--- the player once they are done. Played once, on the player walking into the
--- gate box.
---@param m missionContext
local function showTheHelpTexts(m)
    local marksman = state.cops[3]

    if not dead(marksman) then
        cmd.SET_PLAYER_CONTROL(0, 0)           -- set_player_control ... False
        cmd.SET_FIXED_CAMERA_POSITION(HELP_CAM[1], HELP_CAM[2], HELP_CAM[3], 0.0, 0.0, 0.0)
        cmd.POINT_CAMERA_AT_POINT(HELP_LOOK[1], HELP_LOOK[2], HELP_LOOK[3], 2)
    end
    cmd.PRINT_HELP(HELP_TEXTS[1])              -- print_help 'HELP38'
    m:wait(500)                                -- wait 500
    helpWindow(m, HELP_WINDOWS[1])
    cmd.PRINT_HELP(HELP_TEXTS[2])              -- print_help 'HELP39'
    helpWindow(m, HELP_WINDOWS[2])

    cmd.SET_PLAYER_CONTROL(0, 1)               -- set_player_control ... True
    playback.restoreJumpcut()                  -- restore_camera_jumpcut
    cmd.SET_CAMERA_BEHIND_PLAYER()             -- set_camera_behind_player
    if not dead(marksman) then
        cmd.SET_CHAR_STAY_IN_SAME_PLACE(marksman, 0)
    end

    -- get_controller_mode $18: the pad's help or the keyboard's.
    if cmd.GET_CONTROLLER_MODE() == HELP_PAD_MODE then
        cmd.PRINT_HELP(HELP_PAD)               -- print_help 'HELP58'
    else
        cmd.PRINT_HELP(HELP_KEYS)              -- print_help 'HELP59'
    end

    if not state.gateSceneDone then             -- if $2206 == 0
        for i = 1, 2 do
            local cop = state.cops[i]
            if not dead(cop) then
                cmd.SET_CHAR_PERSONALITY(cop, 30)
                cmd.SET_CHAR_THREAT_SEARCH(cop, 1)
                cmd.SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT(cop, 0)
            end
        end
        if not dead(marksman) then
            cmd.SET_CHAR_THREAT_SEARCH(marksman, 1)
            cmd.SET_CHAR_ACCURACY(marksman, 10)
        end
    end

    state.gateHelpDone = true                  -- $2222 = 1
end

--- The two pairs of lines the crowd says while it is hesitating (:LAWYER4_7645
--- and :LAWYER4_7915). The SCM polled these every frame and issued PLAY and
--- PRINT_NOW on every answer; each line is issued once here, with the SCM's own
--- millisecond gates. $38/$39 make the two pairs take turns, $33/$34 the load.
---@param m missionContext
local function crowdLines(m)
    if not playerOnFoot(RIOT_X, RIOT_Y, RIOT_Z,
        RIOT_NEAR[1], RIOT_NEAR[2], RIOT_NEAR[3]) then
        return
    end

    local since = sinceTimerB(m)
    local first = not state.saidPair1               -- $38 == 0
    local second = state.saidPair1 and not state.saidPair2   -- $38 == 1, $39 == 0
    local pair = first and CROWD_PAIRS[1] or (second and CROWD_PAIRS[2] or nil)
    if pair == nil or since <= pair.startAt then
        return
    end

    if not state.pairLoaded then                    -- $33 == 0
        cmd.LOAD_MISSION_AUDIO(1, pair.keys[1])
        cmd.LOAD_MISSION_AUDIO(2, pair.keys[2])
        state.pairLoaded = true
    elseif not state.pairReady
        and cmd.HAS_MISSION_AUDIO_LOADED(1)
        and cmd.HAS_MISSION_AUDIO_LOADED(2) then
        state.pairReady = true                      -- $34 = 1
    end
    if not state.pairReady then
        return
    end

    if not state.pairPlaying then
        cmd.PLAY_MISSION_AUDIO(1)
        cmd.PRINT_NOW(pair.first[1], pair.first[2], 1)
        state.pairPlaying = true
    end
    if cmd.HAS_MISSION_AUDIO_FINISHED(1) and since > pair.answerAt then
        cmd.PLAY_MISSION_AUDIO(2)
        cmd.PRINT_NOW(pair.second[1], pair.second[2], 1)
        state.saidPair1 = first
        state.saidPair2 = second
        state.pairLoaded, state.pairReady, state.pairPlaying = false, false, false
        state.timerB = m:now()                      -- TIMERB = 0
    end
end

--- The combat loop (:LAWYER4_4080 to :LAWYER4_8849): one pass a frame while any
--- of the three cars is still standing.
---@param m missionContext
local function fightTheRiot(m)
    local function carsGone()
        for _, car in ipairs(state.cars) do
            if not cmd.IS_CAR_DEAD(car) then
                return false
            end
        end
        return true
    end

    -- $38, $39, $33, $34, and the one line at a time the polling stands for.
    state.saidPair1, state.saidPair2 = false, false
    state.pairLoaded, state.pairReady, state.pairPlaying = false, false, false

    while not carsGone() do
        m:wait(0)

        -- The crowd: the first ones hurt join in one at a time, and every one
        -- that dies takes six off the intensity.
        for _, rioter in ipairs(state.rioters) do
            local handle = rioter.handle
            if not dead(handle) then
                if not rioter.turned and not state.crowdTurned
                    and not cmd.IS_CHAR_HEALTH_GREATER(handle, 99) then
                    state.turnedCount = state.turnedCount + 1     -- $2212
                    cmd.CLEAR_CHAR_WAIT_STATE(handle)
                    cmd.SET_CHAR_OBJ_KILL_PLAYER_ON_FOOT(handle, 0)
                    rioter.turned = true
                end
            elseif not rioter.counted then
                state.deadCount = state.deadCount + 1             -- $2198
                calmTheCrowdDown()                                -- gosub 11734
                rioter.counted = true
            end
        end

        -- :LAWYER4_6651: four have turned, or three are down, and the crowd
        -- goes for the player.
        if not state.crowdTurned
            and (state.turnedCount > 3 or state.deadCount > 2) then
            turnTheCrowd(m)
        end

        -- if $2198 > 14 and $2204 == 0: the riot is over, quietly.
        if state.deadCount > RIOT_DEAD_FOR_CALM and not state.intensityZeroed then
            cmd.SET_RIOT_INTENSITY(0)
            state.intensityZeroed = true                          -- $2204 = 1
        end

        -- :LAWYER4_6766: back at the shop, if he never changed.
        if not state.crowdTurned and not state.gearChanged
            and playerOnFoot(SHOP_X, SHOP_Y, SHOP_Z,
                SHOP_CHECK[1], SHOP_CHECK[2], SHOP_CHECK[3]) then
            changeIntoRiotGear(m)
        end

        -- :LAWYER4_6851: the two side cops drop their pistol where they fell.
        for i = 1, 2 do
            local cop = state.cops[i]
            if not state.copPickupTaken[i] and dead(cop) then
                if cmd.DOES_CHAR_EXIST(cop) then
                    local x, y, z = cmd.GET_DEAD_CHAR_PICKUP_COORDS(cop)
                    state.pickups[i] = cmd.CREATE_PICKUP_WITH_AMMO(
                        COP_PICKUP_MODEL, COP_PICKUP_TYPE, COP_PICKUP_AMMO,
                        x, y, z + 0.5)
                end
                state.copPickupTaken[i] = true
            end
        end

        if state.crowdTurned then
            -- :LAWYER4_7055: the gate scene, once, two seconds after the
            -- crowd turned.
            if not state.gateSceneDone
                and sinceTimerB(m) > GATE_SCENE_DELAY then
                showTheGateScene(m)
            end
        else
            crowdLines(m)
        end

        -- :LAWYER4_8144: the two help texts, once, in the gate box.
        if not state.gateHelpDone and playerInBox(GATE_BOX) then
            showTheHelpTexts(m)
        end

        -- :LAWYER4_8754: the last line, once the player is at the riot.
        if not state.arrivalSaid
            and playerAnyMeans(RIOT_X, RIOT_Y, RIOT_Z,
                RIOT_NEAR[1], RIOT_NEAR[2], RIOT_NEAR[3]) then
            cmd.PRINT_NOW(ARRIVAL_TEXT, ARRIVAL_TIME, 1)  -- print_now 'LAW4_13'
            state.timerB = m:now()                        -- TIMERB = 0
            state.arrivalSaid = true                      -- $2211 = 1
        end

        -- gosub @LAWYER4_11669: a car that has been wrecked loses its blip.
        for i, car in ipairs(state.cars) do
            if markers.cars[i] ~= nil and cmd.IS_CAR_DEAD(car) then
                markers.cars[i] = dropBlip(markers.cars[i])
            end
        end
    end
end

--[[--------------------------------------------------------------------------
    The pass
--------------------------------------------------------------------------]]

--- :LAWYER4_8863 to :LAWYER4_9049: the gate one last time, then the pass.
---@param m missionContext
local function passTheMission(m)
    -- :LAWYER4_8863: for the mission where the crowd never turned, the gate is
    -- slid shut here instead, with the same pair of sounds and speed 0.15. It
    -- is the same object this build has no handle for (see the top of the
    -- file), so there is nothing to slide.
    --
    --   add_one_off_sound 3 at 298.0 -313.6 11.0
    --   add_continuous_sound $12 = create_sound 2 at 298.0 -313.6 11.0
    --   while not slide_object $1778 to 304.0 -313.6 11.0 speed 0.15 0.15 ...
    --     wait 0
    --   remove_sound $12
    --   add_one_off_sound 3 at 304.0 -313.6 11.0

    cmd.CLEAR_WANTED_LEVEL(0)                  -- clear_wanted_level $player_char
    cmd.PLAYER_MADE_PROGRESS(1)                -- player_made_progress 1

    -- create_clothes_pickup $1286 = create_clothes_pickup 3 at 364.2 1086.1
    -- 19.0, with $1266 = 1 for :CLOTH2, which this story does not run.
    cmd.CREATE_CLOTHES_PICKUP(364.2, 1086.1, 19.0, 3)

    -- start_new_script @CLOTH2, start_new_script @SER1, and the radar work
    -- around them: the story's hand-over (see the note at the top).

    -- $passed_LAW4_Riot = 1, the tune, 'M_PASS' with the 1000 and the score:
    -- core/mission.lua's pass does all four from `money` below.
    m:passed()
end

--[[--------------------------------------------------------------------------
    The way back out

    The SCM's cleanup (:LAWYER4_9186) and the restore every exit needs:
    control, the widescreen bars, the camera, the blips, streaming, the rubbish,
    the world, the mission audio, the riot and the models. It is safe to run
    twice, so the body can call it on its own way out and the framework still
    has it for a body that failed part-way.
--------------------------------------------------------------------------]]

--- The mission's undo. Safe to run twice.
local function restoreWorld()
    markers.dropAll()

    if state.cutscene then
        cutscene.clear()                       -- clear_cutscene
        state.cutscene = false
    end

    -- The player gets his game back: this is what the old conversion left
    -- behind, with the bars up and no control.
    cmd.SET_PLAYER_CONTROL(0, 1)               -- set_player_control ... True
    cmd.SWITCH_WIDESCREEN(0)                   -- switch_widescreen 0
    cmd.STOP_PLAYER_LOOKING(0)                 -- stop_player_looking
    playback.restoreJumpcut()                  -- restore_camera_jumpcut
    cmd.CLEAR_HELP()                           -- clear_help

    cmd.SWITCH_RUBBISH(1)                      -- switch_rubbish 1
    cmd.SWITCH_STREAMING(1)                    -- switch_streaming 1
    cmd.SWITCH_WORLD_PROCESSING(1)             -- switch_world_processing 1
    cmd.SET_AREA_VISIBLE(0)                    -- set_area_visible 0

    -- The block forces no weather and sets no clock of its own, so there is
    -- nothing of the mission's to hand back here. RELEASE_WEATHER is still
    -- called, the way every other mission's teardown calls it, so a forced
    -- weather a story left standing is let go with the rest.
    cmd.RELEASE_WEATHER()                      -- release_weather

    cmd.CLEAR_MISSION_AUDIO(1)                 -- clear_mission_audio 1
    cmd.CLEAR_MISSION_AUDIO(2)                 -- clear_mission_audio 2
    cmd.SET_RIOT_INTENSITY(0)                  -- set_riot_intensity 0

    -- Everything the mission made that the SCM's cleanup gives its state back:
    -- the crowd out of its wait state and no longer shot-proof, the two cop
    -- pickups taken away, the special characters and models let go.
    for _, rioter in ipairs(state.rioters) do
        if not dead(rioter.handle) then
            cmd.CLEAR_CHAR_WAIT_STATE(rioter.handle)
            cmd.SET_CHAR_ONLY_DAMAGED_BY_PLAYER(rioter.handle, 0)
        end
    end
    for _, cop in ipairs(state.cops) do
        if not dead(cop) then
            cmd.SET_CHAR_ONLY_DAMAGED_BY_PLAYER(cop, 0)
        end
    end
    for i = 1, 2 do
        if state.pickups[i] ~= nil then
            cmd.REMOVE_PICKUP(state.pickups[i])    -- remove_pickup $2223 / $2224
        end
    end
    state.pickups = {}

    -- unload_special_character 4 / 5 and the cutscene's three, for the failure
    -- path: the slots are the engine's own, so unloading an empty one does
    -- nothing.
    for slot = 1, 5 do
        cmd.UNLOAD_SPECIAL_CHARACTER(slot)
    end
    for _, model in ipairs({
        295, 296, 297, 298,                    -- the office
        CAR_MODEL, 262, COP_MODEL, BARREL, COP_PICKUP_MODEL,
    }) do
        cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    end
    cmd.REMOVE_ANIMATION("RIOT")               -- remove_animation 'RIOT'

    -- The $1265 half of the cleanup put the tracksuit pickup back at the shop;
    -- that flag belongs to :CLOTH1, which this story does not run.

    state.rioters, state.cops, state.cars, state.barrels = {}, {}, {}, {}
    state.copPickupTaken = {}
    state.player = nil
    state.pairLoaded, state.pairReady, state.pairPlaying = false, false, false
end

--[[--------------------------------------------------------------------------
    The mission
--------------------------------------------------------------------------]]

---@param m missionContext
local function body(m)
    resetState()
    prepareOffice(m)
    playOfficeCutscene(m)
    returnToTheStreet(m)
    approachTheRiot(m)
    setTheRiotUp(m)
    fightTheRiot(m)
    passTheMission(m)
end

local riot = {}

--- The mission, as core/mission.lua runs it. The id is the SCM's own script
--- name, so a save says the same thing it always did; the money is the SCM's
--- print_with_number_big 'M_PASS' number 1000 / add_score ... += 1000.
---
--- The only way this mission fails is the player's own death or arrest, which
--- core/mission.lua checks after every wait, so there is no `fail` here: the
--- SCM's failure branch (:LAWYER4_9012) is the arrest path, and all it does
--- beyond the failed screen is put $1778 back, which this build has no handle
--- for (see the top of the file).
local def = {
    id = "LAWYER4",
    title = "Riot",
    money = 1000,
    body = body,
    cleanup = restoreWorld,
}

--- Starts the mission. A story calls this from its own thread and the mission
--- runs in it; from the console (`lua run ...start()`) there is no script
--- thread to wait in, so it is given one, the way script.startMission gives a
--- file one.
function riot.start()
    local co, isMain = coroutine.running()
    if co ~= nil and not isMain then
        mission.run(def)
        return
    end
    scheduler.start(function()
        mission.run(def)
    end, "lua:story/vice/missions/riot", true, true)
end

return riot
