-- The Vice City campaign, hand-written: the story a mission belongs to.
--
-- main.scm's main block is a programme of contact points. Each one is a thread
-- of its own (:HOT at the hotel, :LAW1 at the lawyer's office, ...) that watches
-- a box on the map, and each mission is a block the mission table names by
-- offset (DEFINE MISSION 2 AT @HOTEL). core/campaign.lua is that programme in
-- Lua: a mission is an id, what it requires, and where the player walks in.
--
-- This file is the story the manifest runs. It says what is in the programme and
-- then hands the thread to the campaign's loop, which keeps the contact points
-- in step with the progress a save holds. Nothing here runs a mission: a
-- watcher thread does that when the player walks into a point.
--
-- Only the missions that are written in Lua so far are here. The rest of the
-- campaign is not invented to fill the gap: a mission with no body is simply not
-- in the programme yet.

local campaign = require("core.campaign")
local an_old_friend = require("story.vice.missions.an_old_friend")
local the_party = require("story.vice.missions.the_party")
local back_alley_brawl = require("story.vice.missions.back_alley_brawl")
local jury_fury = require("story.vice.missions.jury_fury")
local riot = require("story.vice.missions.riot")

local vice = campaign.new("vice")

-- An Old Friend, main.scm's mission 2. It is available from the start: nothing
-- is passed, so $222 is 0 and the hotel is the mission the story offers.
--
-- The contact point is the hotel door:
--
--   add_sprite_blip_for_contact_point $221 = create_icon_marker_and_sphere 19 at 219.8 -1273.5 11.0
--   change_blip_display $221 display 2
--   locate_player_on_foot_3d $player_char 0 209.5 -1288.9 12.4 radius 1.4 1.8 1.5
--
-- The icon sits on the radar at the hotel and the box the player has to enter
-- is at the door, which the SCM keeps as two places too ($453..$455 for the box,
-- 219.8 -1273.5 11.0 for the icon). Display 2 is the blip alone, so no marker is
-- drawn in the world for this one.
--
-- The walk-in staging the SCM did before launching (the fixed camera, the walk
-- to the door, the widescreen bars) is not the story's: it belongs to the
-- mission, and mission 2 opens on its own cutscene in the hotel room.
vice:mission{
    id = "HOTEL",                            -- script_name 'HOTEL'
    intro = "INT_B",                         -- print_big 'INT_B' 15000 ms 2
    watch = "HOT",                           -- script_name 'HOT'
    contact = {
        x = 209.5, y = -1288.9, z = 12.4,    -- $453 $454 $455
        radius = { 1.4, 1.8, 1.5 },          -- radius 1.4 1.8 1.5
        marker = { 219.8, -1273.5, 11.0 },
        icon = 19,                           -- create_icon_marker_and_sphere 19
        display = radar.blipOnly,            -- change_blip_display $221 display 2
    },
    start = an_old_friend.start,
}

-- The Party, mission 3. The hotel's teardown is what makes it available:
--
--   $222 = 1
--   add_sprite_blip_for_contact_point $223 = create_icon_marker_and_sphere $417 at $456 $457 $458
--   terminate_all_scripts_with_this_name 'LAW1'
--   start_new_script @LAW1
--
-- `requires = "HOTEL"` is all of that, done by the story: passing the hotel
-- makes the lawyer mission the one on offer, and the story keeps the 'LAW1'
-- watcher thread for its point the way it kept 'HOT' for the hotel's.
--
-- The mission itself is hand-written in Lua now: story/vice/missions/the_party.lua
-- is the :LAWYER1 block, from the office cutscene to the drop-off at the club.
-- `intro` is the print_big the 'LAW1' watcher did before it launched the
-- mission (:LAW1_35), and the story's watcher starts the body from the point
-- above.
vice:mission{
    id = "LAWYER1",                          -- script_name 'LAWYER1'
    requires = "HOTEL",                      -- $222 = 1
    watch = "LAW1",                          -- script_name 'LAW1'
    intro = "LAW_1",                         -- print_big 'LAW_1' 15000 ms 2
    contact = {
        x = 119.2, y = -826.9, z = 9.7,      -- $456 $457 $458
        radius = { 1.2, 1.2, 2.0 },          -- radius 1.2 1.2 2.0
        icon = 9,                            -- $417
    },
    start = the_party.start,
}

-- Back Alley Brawl, mission 4. The Party's pass opens it:
--
--   $passed_LAW1_The_Party = 1
--   ...
--   start_new_script @LAW2
--
-- and the 'LAW2' watcher then watches the lawyer's box with the blip the
-- hotel's pass put up ($223, icon $417), printing 'LAW_2' before it launches
-- mission 4. story/vice/missions/back_alley_brawl.lua is the :LAWYER2 block.
vice:mission{
    id = "LAWYER2",                          -- script_name 'LAWYER2'
    requires = "LAWYER1",                    -- start_new_script @LAW2
    watch = "LAW2",                          -- script_name 'LAW2'
    intro = "LAW_2",                         -- print_big 'LAW_2' 15000 ms 2
    contact = {
        x = 119.2, y = -826.9, z = 9.7,      -- $456 $457 $458
        radius = { 1.2, 1.2, 2.0 },          -- radius 1.2 1.2 2.0
        icon = 9,                            -- $417
    },
    start = back_alley_brawl.start,
}

-- Jury Fury, mission 5, opened by Back Alley Brawl's pass (start_new_script
-- @LAW3). Same box, same blip, and the watcher prints 'LAW_3' before mission 5.
-- story/vice/missions/jury_fury.lua is the :LAWYER3 block.
vice:mission{
    id = "LAWYER3",                          -- script_name 'LAWYER3'
    requires = "LAWYER2",                    -- start_new_script @LAW3
    watch = "LAW3",                          -- script_name 'LAW3'
    intro = "LAW_3",                         -- print_big 'LAW_3' 15000 ms 2
    contact = {
        x = 119.2, y = -826.9, z = 9.7,      -- $456 $457 $458
        radius = { 1.2, 1.2, 2.0 },          -- radius 1.2 1.2 2.0
        icon = 9,                            -- $417
    },
    start = jury_fury.start,
}

-- Riot, mission 6, the last of the lawyer's: Jury Fury's pass sets $867 and
-- starts @LAW4, whose watcher prints 'LAW_4' before mission 6. The blip is
-- still $223; that mission's own pass is what takes it down and puts the next
-- contact's up. story/vice/missions/riot.lua is the :LAWYER4 block.
vice:mission{
    id = "LAWYER4",                          -- script_name 'LAWYER4'
    requires = "LAWYER3",                    -- $867 = 1, start_new_script @LAW4
    watch = "LAW4",                          -- script_name 'LAW4'
    intro = "LAW_4",                         -- print_big 'LAW_4' 15000 ms 2
    contact = {
        x = 119.2, y = -826.9, z = 9.7,      -- $456 $457 $458
        radius = { 1.2, 1.2, 2.0 },          -- radius 1.2 1.2 2.0
        icon = 9,                            -- $417
    },
    start = riot.start,
}

-- main.scm's main block opens with the world itself: the player is put at the
-- hotel before anything else. The engine does not make a player on its own, and
-- a world without one crashes the hud and the water as soon as a frame is
-- drawn, so a story has to do it before its first tick.
cmd.REQUEST_COLLISION(209.5, -1288.9)        -- request_collision 209.5 -1288.9
cmd.LOAD_SCENE(209.5, -1288.9, 12.4)         -- load_scene 209.5 -1288.9 12.4
cmd.CREATE_PLAYER(0, 209.5, -1288.9, 12.4)   -- create_player 0 ...
cmd.SET_CAMERA_BEHIND_PLAYER()               -- set_camera_behind_player

vice:run()
