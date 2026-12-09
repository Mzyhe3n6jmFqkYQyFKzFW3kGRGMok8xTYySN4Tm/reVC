-- Free roam: the world of main.scm's freeroam_miami.scm
-- (utils/scm/freeroam_miami.scm, the converter's input), as the story entry of
-- the Free roam campaign.
--
-- It runs once when the campaign starts and is two blocks of world setup in
-- the SCM's order: the main block's player, doors, pickups, phones, properties,
-- garages and radar points (lines 66-423), and :INITIAL, the setup the main
-- block launches at line 80 with load_and_launch_mission_internal 0: the zone
-- table, the restarts, the closed doors and set pieces, the car generators, the
-- health, armour and adrenaline pickups, the 100 hidden packages and the one
-- clothes box (lines 1465-2475). :INITIAL is written out where it is launched.
--
-- The world is data. Each table below holds one row per SCM line, in the SCM's
-- order for that kind, with a column comment above it; the loop after the table
-- is the only code that walks it. A generator's create and switch are one row,
-- because the switch is part of the same generator. The helpers ahead of the
-- data carry the SCM idioms: a sprite blip (radar has the coordinate blip and
-- its icon as two calls), a never-removed object with the settings that follow
-- it, a garage with its door switches, and a generator table with its
-- create-and-switch pair.
--
-- What is not here is not world setup:
--   * :PICKUPS, :PACKAGE and CLOTH1..CLOTH9 (lines 450-1461) are separate
--     threads: the shops' clothes boxes and the per-frame clothes logic, the
--     collectable progress messages and the wardrobe teleports. They need a
--     thread that keeps running; this one sets the world up and ends.
--   * the main block's :Noname_1_4716 loop (lines 424-448) repeats for ever:
--     it watches the progress percentage and gives the player the suit pickup
--     at the mansion once. There is no end state in it to write, and the
--     clothes box it makes is the one at -382.6 -585.9, not a shop box.
--
-- script_name 'INITIAL' and terminate_this_script are left out: the entry
-- already carries the story's name from the manifest, and ending the chunk is
-- how this setup thread ends.
--
-- The coordinate and price values the tables below use are inlined in them.
-- The SCM also sets scratch slots nothing here reads ($9, $116..$118,
-- $158..$160, $176..$178, $223, $228, the $passed_* mission points, $251..$274
-- and the film-studio gate times); those are left out rather than named. $7 =
-- 250 and $461 = 0, which the SCM's other threads do read, keep names below.

-- A sprite blip: radar.addCoord puts the blip up and radar.sprite names its
-- icon, the same two calls the hand body in core/cmd/radar.lua makes. The two
-- short-range forms have their own module methods further down. contact is the
-- mission icon kind.
local function spriteBlip(x, y, z, icon, contact)
    local blip = radar.addCoord(x, y, z,
        contact and radar.contact or radar.coord, radar.both)
    radar.sprite(blip, icon)
    return blip
end

-- The models below are the SCM's ids, and the engine's methods take a name, so
-- every create runs its argument through this (core/cmd/model.lua is the one
-- translation the converted opcodes use too).
local modelArg = require("core.cmd.model")

-- An object the SCM keeps for the whole game, with the optional settings that
-- follow its create: a heading, a turn, an interior, collision and dynamic.
local function placeObject(model, x, y, z, heading, turnTarget, turnBy,
    interior, collision, dynamic)
    local object = objects.createNoOffset(modelArg.arg("CREATE_OBJECT_NO_OFFSET",
        model), x, y, z)
    if heading ~= nil then objects.setHeading(object, heading) end
    if turnTarget ~= nil then
        objects.rotate(object, turnTarget, turnBy or turnTarget, 0)
    end
    if interior ~= nil then objects.setAreaVisible(object, interior) end
    if collision ~= nil then objects.setCollision(object, collision) end
    if dynamic ~= nil then objects.setDynamic(object, dynamic) end
    objects.dontRemove(object)
    return object
end

-- A garage and the three settings the SCM gives some of them: a rotating door,
-- the special camera turned off, and how many cars it holds.
local function putGarage(type, x1, y1, z1, x2, y2, z2, depthX, depthY,
    rotating, noCamera, maxCars)
    local garage = world.setGarage(x1, y1, z1, x2, y2, depthX, depthY, z2, type)
    if rotating then world.setRotatingGarageDoor(garage) end
    if noCamera then camera.noSpecialForThisGarage(garage) end
    if maxCars then world.setMaximumNumberOfCarsInGarage(garage, maxCars) end
    return garage
end

-- One generator row is the SCM's create and switch pair: make it, then give it
-- the SCM's cars_to_generate_to value (0 off, 101 on).
local function putGenerators(list)
    for _, g in ipairs(list) do
        local generator = vehicles.createGenerator(g[2], g[3], g[4], g[5],
            modelArg.arg("CREATE_CAR_GENERATOR", g[1]), g[6], g[7], g[8], g[9],
            g[10], g[11], g[12])
        vehicles.switchGenerator(generator, g[13])
    end
end

-- main block, lines 67-75: the splash, the fade and the game's numbers.
script.loadSplashScreen("SPLASH1")           -- load_splash_screen 'SPLASH1'
playback.fadeColour(0, 0, 0)                 -- set_fading_colour 0 0 0
playback.fade(0, false)                      -- do_fade 0 0 (in, as a number)
script.setTotalNumberOfMissions(0)           -- set_total_number_of_missions 0
script.setProgressTotal(17)                  -- set_progress_total 17
game.setMaxWantedLevel(6)                    -- set_max_wanted_level 6
pickups.setCollectable1Total(100)            -- set_collectable1_total 100
scheduler.setDeatharrest(false)              -- set_deatharrest_state 0
clock.setTimeOfDay(12, 0)                    -- set_time_of_day 12 0

-- lines 76-79: the scene and the player in it. create_player answers the slot,
-- player.ped the ped handle create_emulated_actor_from_player made from it.
world.requestCollision(79.6875, -867.25)     -- request_collision 79.6875 -867.25
streaming.loadScene(79.6875, -867.25, 10.5)  -- load_scene 79.6875 -867.25 10.5
local playerIndex = player.create(0, 79.6875, -867.25, -100.0)
local playerActor = player.ped(playerIndex)

-- The SCM's DEFINE OBJECTS header: the model table the engine keeps streamed
-- for the whole script. A Lua script has no such header, so the ids the tables
-- below use are requested once. The number is the model's IDE id, the key the
-- SCM's #name.
local MODEL = {
    ADRENALINE = 367,
    BNK_GRILL01 = 4577,
    BODYARMOUR = 368,
    BRIBE = 375,
    B_HSE_DOORS = 857,
    CI_BACKGATECLOSE = 2321,
    CI_GATESCLOSED = 2320,
    CI_JETYGATESCLOSED = 2328,
    DK_CAMJONESDOOR = 826,
    DTHOTRING_A = 2043,
    DTN_STADDOORA = 2034,
    DTN_STADDOORB = 2045,
    DTS_BBDOOR = 1806,
    DTS_GS_LIFTDOORL = 1797,
    DTS_GS_LIFTDOORR = 1796,
    DTS_SOAPYTITWANK_A = 1803,
    DTS_SPOT_A = 1802,
    DT_GSPOT_STAIRS = 2027,
    ELECTRICGATE = 303,
    GOLF_GATESCLOSED = 2167,
    HAITAXIDR = 1717,
    HEALTH = 366,
    ICEDOOR = 1457,
    INFO = 365,
    MANSION_NEW_DOORS = 2562,
    MAN_DOORCLOSED = 2563,
    NHAITPLATDR = 1698,
    NHAITPLATDRR = 1699,
    OD_CELLDOOR02 = 3683,
    PH_BUILD_DR_CLOSED = 3703,
    PRINTDOOOR = 1604,
    SPAD_DR_CLOSED1 = 3709,
    SPAD_DR_CLOSED2 = 3713,
    SPAD_DR_CLOSED3 = 3707,
    STRIPCLBDRCLSD = 3062,
    STRPBCKDRCLSD = 4715,
    UNROCKETED_WIN1 = 4582,
    WSHPERDRCLSD = 3073,
}
for _, id in pairs(MODEL) do
    streaming.request(id)
end
streaming.loadAllModelsNow()

--[[--------------------------------------------------------------------------
    :INITIAL, lines 1465-2475: the world setup the main block launches.
--------------------------------------------------------------------------]]
local missionTimer = 250                    -- $7

-- lines 1501-1510: ten short-range radar icons (x, y, z, icon).
local INITIAL_ICONS = {
    { -63.4, -1481.8, 9.4, 16 },
    { 364.9, 1055.7, 18.2, 16 },
    { -677.0, 1205.6, 10.0, 16 },
    { 202.7, -474.1, 10.1, 18 },
    { 364.9, 1078.0, 18.0, 18 },
    { -967.5, -693.2, 10.3, 18 },
    { -3.8, -1265.8, 12.0, 27 },
    { 319.0, 441.3, 12.0, 27 },
    { -903.0, -1261.1, 12.0, 27 },
    { -876.2, -105.5, 12.0, 27 },
}
for _, icon in ipairs(INITIAL_ICONS) do
    radar.addShortRangeSpriteForCoord(icon[1], icon[2], icon[3], icon[4])
end

-- lines 1511-1514: the hospital and police restart points.
local RESTARTS = {
    { "hospital", 493.5, 703.1, 11.1, 90.0 },
    { "police", 508.9, 506.8, 10.3, 174.0 },
    { "hospital", -108.3, -974.4, 9.4, 283.9 },
    { "police", 398.8, -469.7, 10.7, 323.0 },
}
for _, restart in ipairs(RESTARTS) do
    if restart[1] == "hospital" then
        script.addHospitalRestart(restart[2], restart[3], restart[4], restart[5])
    else
        script.addPoliceRestart(restart[2], restart[3], restart[4], restart[5])
    end
end

-- lines 1515-1871: the walker density, gang densities, cop threshold and the
-- like for each zone label (label, then the twelve numbers).
local PED_ZONES = {
    { "STREET4", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "STREET4", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "RICH2", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "RICH2", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "CLUB2", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "CLUB2", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "SHOP3", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "SHOP3", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "STREET3", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "STREET3", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "SHOP2", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "SHOP2", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "OCEAND1", 1, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "OCEAND1", 0, 35, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "OCEAND2", 1, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "OCEAND2", 0, 35, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "BEACH1", 1, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "BEACH1", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "BEACH2", 1, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "BEACH2", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "BEACH3", 1, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "BEACH3", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "STREET2", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "STREET2", 0, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "CONSTRU", 1, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "CONSTRU", 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "CLUB1", 1, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "CLUB1", 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GOLF1", 1, 3, 0, 0, 0, 0, 0, 0, 0, 1000, 0, 0 },
    { "GOLF1", 0, 0, 0, 0, 0, 0, 0, 0, 0, 1000, 0, 0 },
    { "GOLF2", 1, 2, 0, 0, 0, 0, 0, 0, 0, 1000, 0, 0 },
    { "GOLF2", 0, 0, 0, 0, 0, 0, 0, 0, 0, 1000, 0, 0 },
    { "STREET1", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "STREET1", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "RICH1", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "RICH1", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "SHOP1", 1, 200, 0, 0, 0, 0, 20, 0, 0, 0, 0, 30 },
    { "SHOP1", 0, 200, 0, 0, 0, 0, 20, 0, 0, 0, 0, 30 },
    { "TOUR1", 1, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "TOUR1", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "TOUR2", 1, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "TOUR2", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "AIRPORT", 1, 13, 0, 0, 0, 0, 50, 0, 0, 0, 0, 40 },
    { "AIRPORT", 0, 10, 0, 0, 0, 0, 50, 0, 0, 0, 0, 30 },
    { "TERMINL", 1, 13, 0, 0, 0, 0, 50, 0, 0, 0, 0, 40 },
    { "TERMINL", 0, 8, 0, 0, 0, 0, 50, 0, 0, 0, 0, 30 },
    { "DOCKS", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "DOCKS", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "STREET6", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "STREET6", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "STREET5", 1, 4, 0, 0, 100, 0, 0, 0, 0, 0, 0, 40 },
    { "STREET5", 0, 5, 0, 0, 200, 0, 0, 0, 0, 0, 0, 30 },
    { "SHOP4", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "SHOP4", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "SHOP5", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "SHOP5", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "BUSINES", 1, 18, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40 },
    { "BUSINES", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { "TESTT", 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { "TESTT", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { "BIKAREA", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "BIKAREA", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GANG2", 1, 13, 0, 250, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GANG2", 0, 10, 0, 250, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GHETTO1", 1, 13, 0, 150, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GHETTO1", 0, 10, 0, 150, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GHETTO2", 1, 13, 150, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GHETTO2", 0, 10, 150, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "RICH3", 1, 13, 0, 0, 0, 0, 50, 0, 0, 0, 0, 40 },
    { "RICH3", 0, 10, 0, 0, 0, 0, 50, 0, 0, 0, 0, 40 },
    { "GANG1", 1, 13, 0, 0, 0, 1000, 0, 0, 0, 0, 0, 0 },
    { "GANG1", 0, 13, 0, 0, 0, 1000, 0, 0, 0, 0, 0, 0 },
    { "BAGGAG", 1, 5, 0, 0, 0, 0, 1000, 0, 0, 0, 0, 0 },
    { "BAGGAG", 0, 5, 0, 0, 0, 0, 1000, 0, 0, 0, 0, 0 },
    { "ICCREAM", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "ICCREAM", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "BOATYRD", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "BOATYRD", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "KAUFCAB", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "KAUFCAB", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "PRINTWK", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "PRINTWK", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "CARYRD", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "CARYRD", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "PORNSTU", 1, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "PORNSTU", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "ARMYBAS", 1, 18, 0, 0, 1000, 0, 0, 0, 0, 0, 0, 0 },
    { "ARMYBAS", 0, 18, 0, 0, 1000, 0, 0, 0, 0, 0, 0, 0 },
}
for _, zone in ipairs(PED_ZONES) do
    peds.setZoneInfo(zone[1], table.unpack(zone, 2))
end

-- the same for the cars in the zone (label and twelve numbers).
local CAR_ZONES = {
    { "STREET4", 1, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "STREET4", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "RICH2", 1, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "RICH2", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "CLUB2", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "CLUB2", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP3", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP3", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "STREET3", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "STREET3", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP2", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP2", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "OCEAND1", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70 },
    { "OCEAND1", 0, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 60 },
    { "OCEAND2", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70 },
    { "OCEAND2", 0, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 60 },
    { "BEACH1", 1, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70 },
    { "BEACH1", 0, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70 },
    { "BEACH2", 1, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70 },
    { "BEACH2", 0, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70 },
    { "BEACH3", 1, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70 },
    { "BEACH3", 0, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 70 },
    { "STREET2", 1, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "STREET2", 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "CONSTRU", 1, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "CONSTRU", 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "CLUB1", 1, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "CLUB1", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "GOLF1", 1, 3, 0, 0, 0, 0, 0, 0, 0, 1000, 0, 0 },
    { "GOLF1", 0, 0, 0, 0, 0, 0, 0, 0, 0, 1000, 0, 0 },
    { "GOLF2", 1, 2, 0, 0, 0, 0, 0, 0, 0, 1000, 0, 0 },
    { "GOLF2", 0, 0, 0, 0, 0, 0, 0, 0, 0, 1000, 0, 0 },
    { "STREET1", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "STREET1", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "RICH1", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "RICH1", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP1", 1, 12, 0, 0, 50, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP1", 0, 9, 0, 0, 50, 0, 0, 0, 0, 0, 0, 50 },
    { "TOUR1", 1, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "TOUR1", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "TOUR2", 1, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "TOUR2", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "AIRPORT", 1, 12, 0, 0, 0, 0, 50, 0, 0, 0, 0, 50 },
    { "AIRPORT", 0, 12, 0, 0, 0, 0, 50, 0, 0, 0, 0, 50 },
    { "TERMINL", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "TERMINL", 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "DOCKS", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "DOCKS", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "STREET6", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "STREET6", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "STREET5", 1, 6, 0, 0, 100, 0, 0, 0, 0, 0, 0, 50 },
    { "STREET5", 0, 6, 0, 0, 200, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP4", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP4", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP5", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "SHOP5", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "BUSINES", 1, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "BUSINES", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "TESTT", 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { "TESTT", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { "BIKAREA", 1, 12, 0, 0, 0, 0, 0, 100, 0, 0, 0, 10 },
    { "BIKAREA", 0, 10, 0, 0, 0, 0, 0, 100, 0, 0, 0, 10 },
    { "GANG2", 1, 12, 0, 250, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GANG2", 0, 10, 0, 250, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GHETTO1", 1, 12, 0, 150, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GHETTO1", 0, 10, 0, 150, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GHETTO2", 1, 12, 200, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "GHETTO2", 0, 10, 200, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "RICH3", 1, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "RICH3", 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { "GANG1", 1, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { "GANG1", 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { "BAGGAG", 1, 3, 0, 0, 0, 0, 1000, 0, 0, 0, 0, 0 },
    { "BAGGAG", 0, 3, 0, 0, 0, 0, 1000, 0, 0, 0, 0, 0 },
    { "ICCREAM", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "ICCREAM", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "BOATYRD", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "BOATYRD", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "KAUFCAB", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "KAUFCAB", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "PRINTWK", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "PRINTWK", 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10 },
    { "CARYRD", 1, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "CARYRD", 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "PORNSTU", 1, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "PORNSTU", 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "ARMYBAS", 1, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
    { "ARMYBAS", 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20 },
}
for _, zone in ipairs(CAR_ZONES) do
    vehicles.setZoneInfo(zone[1], table.unpack(zone, 2))
end

-- the civilian car mix of each zone (label and twelve numbers).
local CIVILIAN_ZONES = {
    { "STREET4", 1, 300, 0, 350, 200, 0, 0, 100, 50, 0, 500, 500 },
    { "STREET4", 0, 250, 0, 300, 250, 0, 0, 150, 50, 0, 500, 500 },
    { "RICH2", 1, 300, 0, 350, 200, 0, 0, 100, 50, 0, 500, 500 },
    { "RICH2", 0, 250, 0, 300, 250, 0, 0, 150, 50, 0, 500, 500 },
    { "CLUB2", 1, 300, 0, 350, 200, 0, 0, 100, 50, 0, 500, 500 },
    { "CLUB2", 0, 250, 0, 300, 250, 0, 0, 150, 50, 0, 500, 500 },
    { "SHOP3", 1, 300, 0, 350, 200, 0, 0, 100, 50, 0, 500, 500 },
    { "SHOP3", 0, 250, 0, 300, 250, 0, 0, 150, 50, 0, 500, 500 },
    { "STREET3", 1, 300, 0, 350, 200, 0, 0, 100, 50, 0, 500, 500 },
    { "STREET3", 0, 250, 0, 300, 250, 0, 0, 150, 50, 0, 500, 500 },
    { "SHOP2", 1, 300, 0, 350, 200, 0, 0, 100, 50, 0, 500, 500 },
    { "SHOP2", 0, 250, 0, 300, 250, 0, 0, 150, 50, 0, 500, 500 },
    { "OCEAND1", 1, 200, 0, 250, 300, 0, 0, 150, 100, 0, 500, 500 },
    { "OCEAND1", 0, 200, 0, 250, 350, 0, 0, 150, 50, 0, 500, 500 },
    { "OCEAND2", 1, 200, 0, 250, 300, 0, 0, 150, 100, 0, 500, 500 },
    { "OCEAND2", 0, 200, 0, 250, 350, 0, 0, 150, 50, 0, 500, 500 },
    { "BEACH1", 1, 300, 0, 250, 300, 0, 0, 100, 50, 0, 500, 500 },
    { "BEACH1", 0, 300, 0, 250, 300, 0, 0, 150, 0, 0, 500, 500 },
    { "BEACH2", 1, 260, 0, 240, 300, 0, 0, 100, 100, 0, 500, 500 },
    { "BEACH2", 0, 200, 0, 300, 350, 0, 0, 100, 50, 0, 500, 500 },
    { "BEACH3", 1, 200, 0, 200, 300, 0, 0, 100, 100, 100, 500, 500 },
    { "BEACH3", 0, 200, 0, 300, 300, 0, 0, 100, 0, 100, 500, 500 },
    { "STREET2", 1, 325, 0, 350, 200, 0, 0, 75, 50, 0, 500, 500 },
    { "STREET2", 0, 250, 0, 300, 250, 0, 0, 150, 50, 0, 500, 500 },
    { "CONSTRU", 1, 200, 200, 0, 0, 500, 0, 50, 0, 50, 500, 500 },
    { "CONSTRU", 0, 200, 200, 0, 0, 500, 0, 50, 0, 50, 500, 500 },
    { "CLUB1", 1, 170, 0, 350, 350, 0, 0, 100, 0, 30, 500, 500 },
    { "CLUB1", 0, 170, 0, 350, 350, 0, 0, 100, 0, 30, 500, 500 },
    { "STREET1", 1, 225, 550, 100, 0, 0, 0, 75, 0, 50, 500, 500 },
    { "STREET1", 0, 250, 500, 100, 0, 0, 0, 100, 0, 50, 500, 500 },
    { "RICH1", 1, 100, 0, 400, 400, 0, 0, 100, 0, 0, 500, 500 },
    { "RICH1", 0, 100, 0, 400, 400, 0, 0, 100, 0, 0, 500, 500 },
    { "SHOP1", 1, 250, 250, 200, 0, 100, 0, 200, 0, 0, 500, 500 },
    { "SHOP1", 0, 250, 250, 200, 0, 100, 0, 200, 0, 0, 500, 500 },
    { "TOUR1", 1, 900, 0, 0, 0, 0, 0, 50, 0, 50, 800, 200 },
    { "TOUR1", 0, 900, 0, 0, 0, 0, 0, 50, 0, 50, 800, 200 },
    { "TOUR2", 1, 900, 0, 0, 0, 0, 0, 50, 0, 50, 800, 200 },
    { "TOUR2", 0, 900, 0, 0, 0, 0, 0, 50, 0, 50, 800, 200 },
    { "AIRPORT", 1, 0, 0, 0, 0, 1000, 0, 0, 0, 0, 900, 100 },
    { "AIRPORT", 0, 0, 0, 0, 0, 1000, 0, 0, 0, 0, 900, 100 },
    { "TERMINL", 1, 200, 0, 300, 300, 0, 0, 200, 0, 0, 500, 500 },
    { "TERMINL", 0, 200, 0, 300, 300, 0, 0, 200, 0, 0, 500, 500 },
    { "DOCKS", 1, 0, 100, 0, 0, 700, 200, 0, 0, 0, 500, 500 },
    { "DOCKS", 0, 0, 100, 0, 0, 700, 200, 0, 0, 0, 500, 500 },
    { "STREET6", 1, 200, 0, 300, 300, 0, 0, 200, 0, 0, 500, 500 },
    { "STREET6", 0, 200, 0, 300, 300, 0, 0, 200, 0, 0, 500, 500 },
    { "STREET5", 1, 200, 700, 0, 0, 70, 0, 30, 0, 0, 500, 500 },
    { "STREET5", 0, 200, 700, 0, 0, 70, 0, 30, 0, 0, 500, 500 },
    { "SHOP4", 1, 300, 350, 50, 0, 100, 0, 100, 0, 100, 500, 500 },
    { "SHOP4", 0, 300, 350, 50, 0, 100, 0, 100, 0, 100, 500, 500 },
    { "SHOP5", 1, 300, 350, 50, 0, 100, 0, 100, 0, 100, 500, 500 },
    { "SHOP5", 0, 300, 350, 50, 0, 100, 0, 100, 0, 100, 500, 500 },
    { "BUSINES", 1, 50, 0, 350, 350, 0, 0, 100, 0, 150, 500, 500 },
    { "BUSINES", 0, 50, 0, 250, 250, 0, 0, 300, 0, 150, 500, 500 },
    { "BIKAREA", 1, 350, 300, 0, 0, 100, 0, 100, 0, 150, 500, 500 },
    { "BIKAREA", 0, 350, 300, 0, 0, 100, 0, 100, 0, 150, 500, 500 },
    { "GANG2", 1, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "GANG2", 0, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "GHETTO1", 1, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "GHETTO1", 0, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "GHETTO2", 1, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "GHETTO2", 0, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "RICH3", 1, 50, 0, 400, 400, 50, 0, 50, 0, 50, 500, 500 },
    { "RICH3", 0, 50, 0, 400, 400, 50, 0, 50, 0, 50, 500, 500 },
    { "GANG1", 1, 50, 0, 400, 400, 50, 0, 50, 0, 50, 500, 500 },
    { "GANG1", 0, 50, 0, 400, 400, 50, 0, 50, 0, 50, 500, 500 },
    { "ICCREAM", 1, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "ICCREAM", 0, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "BOATYRD", 1, 0, 100, 0, 0, 700, 200, 0, 0, 0, 500, 500 },
    { "BOATYRD", 0, 0, 100, 0, 0, 700, 200, 0, 0, 0, 500, 500 },
    { "KAUFCAB", 1, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "KAUFCAB", 0, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "PRINTWK", 1, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "PRINTWK", 0, 200, 600, 0, 0, 100, 0, 50, 0, 50, 500, 500 },
    { "CARYRD", 1, 200, 0, 300, 300, 0, 0, 200, 0, 0, 500, 500 },
    { "CARYRD", 0, 200, 0, 300, 300, 0, 0, 200, 0, 0, 500, 500 },
    { "PORNSTU", 1, 200, 700, 0, 0, 70, 0, 30, 0, 0, 500, 500 },
    { "PORNSTU", 0, 200, 700, 0, 0, 70, 0, 30, 0, 0, 500, 500 },
}
for _, zone in ipairs(CIVILIAN_ZONES) do
    vehicles.setZoneCivilianInfo(zone[1], table.unpack(zone, 2))
end

-- the gang group each zone keeps by day and by night (label, day, group).
local ZONE_GROUPS = {
    { "STREET4", 1, 7 },
    { "STREET4", 0, 8 },
    { "RICH2", 1, 27 },
    { "RICH2", 0, 28 },
    { "CLUB2", 1, 57 },
    { "CLUB2", 0, 58 },
    { "SHOP3", 1, 35 },
    { "SHOP3", 0, 36 },
    { "STREET3", 1, 5 },
    { "STREET3", 0, 6 },
    { "SHOP2", 1, 33 },
    { "SHOP2", 0, 34 },
    { "OCEAND1", 1, 63 },
    { "OCEAND1", 0, 64 },
    { "OCEAND2", 1, 65 },
    { "OCEAND2", 0, 66 },
    { "BEACH1", 1, 45 },
    { "BEACH1", 0, 46 },
    { "BEACH2", 1, 47 },
    { "BEACH2", 0, 48 },
    { "BEACH3", 1, 49 },
    { "BEACH3", 0, 50 },
    { "STREET2", 1, 3 },
    { "STREET2", 0, 4 },
    { "CONSTRU", 1, 17 },
    { "CONSTRU", 0, 18 },
    { "CLUB1", 1, 55 },
    { "CLUB1", 0, 56 },
    { "GOLF1", 1, 41 },
    { "GOLF1", 0, 42 },
    { "GOLF2", 1, 43 },
    { "GOLF2", 0, 44 },
    { "STREET1", 1, 1 },
    { "STREET1", 0, 2 },
    { "RICH1", 1, 25 },
    { "RICH1", 0, 26 },
    { "SHOP1", 1, 31 },
    { "SHOP1", 0, 32 },
    { "TOUR1", 1, 19 },
    { "TOUR1", 0, 20 },
    { "TOUR2", 1, 21 },
    { "TOUR2", 0, 22 },
    { "AIRPORT", 1, 51 },
    { "AIRPORT", 0, 52 },
    { "TERMINL", 1, 53 },
    { "TERMINL", 0, 54 },
    { "DOCKS", 1, 15 },
    { "DOCKS", 0, 16 },
    { "STREET6", 1, 23 },
    { "STREET6", 0, 24 },
    { "STREET5", 1, 9 },
    { "STREET5", 0, 10 },
    { "SHOP4", 1, 37 },
    { "SHOP4", 0, 38 },
    { "SHOP5", 1, 39 },
    { "SHOP5", 0, 40 },
    { "BUSINES", 1, 11 },
    { "BUSINES", 0, 12 },
    { "TESTT", 1, 11 },
    { "TESTT", 0, 12 },
    { "BIKAREA", 1, 13 },
    { "BIKAREA", 0, 14 },
    { "GANG2", 1, 61 },
    { "GANG2", 0, 61 },
    { "GHETTO1", 1, 59 },
    { "GHETTO1", 0, 60 },
    { "GHETTO2", 1, 61 },
    { "GHETTO2", 0, 62 },
    { "RICH3", 1, 29 },
    { "RICH3", 0, 30 },
    { "GANG1", 1, 59 },
    { "GANG1", 0, 60 },
    { "TERMINL", 1, 59 },
    { "TERMINL", 0, 60 },
    { "ICCREAM", 1, 61 },
    { "ICCREAM", 0, 62 },
    { "BOATYRD", 1, 15 },
    { "BOATYRD", 0, 16 },
    { "KAUFCAB", 1, 59 },
    { "KAUFCAB", 0, 59 },
    { "PRINTWK", 1, 59 },
    { "PRINTWK", 0, 60 },
    { "CARYRD", 1, 23 },
    { "CARYRD", 0, 24 },
    { "PORNSTU", 1, 9 },
    { "PORNSTU", 0, 10 },
    { "ARMYBAS", 1, 51 },
    { "ARMYBAS", 0, 52 },
}
for _, zone in ipairs(ZONE_GROUPS) do
    world.setZoneGroup(zone[1], zone[2], zone[3])
end

-- the gang settings: cars, weapons and the two ped threat ratios.
local GANG_CARS = {
    { 4, 215 },
    { 0, 164 },
    { 1, 142 },
    { 2, 179 },
    { 5, 166 },
}
for _, gang in ipairs(GANG_CARS) do
    peds.setGangCarModel(gang[1], gang[2])
end

local GANG_WEAPONS = {
    { 0, 2, 0 },
    { 1, 2, 0 },
    { 2, 2, 0 },
    { 3, 2, 2 },
    { 5, 2, 0 },
    { 4, 2, 2 },
    { 6, 2, 2 },
}
for _, gang in ipairs(GANG_WEAPONS) do
    peds.setGangWeapons(gang[1], gang[2], gang[3])
end

local GANG_THREATS = {
    { 7, 256 },
    { 8, 128 },
}
for _, threat in ipairs(GANG_THREATS) do
    peds.setThreatForType(threat[1], threat[2])
end

player.setGangAttackWithCops(4, 1)           -- set_gang_attack_player_with_cops 4 ...

-- lines 1872-1977: the closed doors and set pieces, each kept for good.
-- model, x, y, z, heading, turn target, turn by, interior,
-- collision, dynamic
local INITIAL_OBJECTS = {
    { MODEL.MANSION_NEW_DOORS, -391.19, -575.906, 24.071 },
    { MODEL.MAN_DOORCLOSED, -378.542, -554.006, 20.067 },
    { MODEL.WSHPERDRCLSD, -266.496, -1214.563, 9.02 },
    { MODEL.HAITAXIDR, -1010.466, 199.125, 11.95 },
    { MODEL.B_HSE_DOORS, -640.012, -1485.941, 15.457 },
    { MODEL.STRIPCLBDRCLSD, 97.203, -1469.731, 10.578 },
    { MODEL.STRPBCKDRCLSD, 68.988, -1444.2419, 10.727 },
    { MODEL.ELECTRICGATE, -1114.1, 67.0, 10.1, 90.0 },
    { MODEL.ELECTRICGATE, 298.0, -313.6, 11.0 },
    { MODEL.ELECTRICGATE, -989.9, -1252.2, 10.4, 249.0 },
    { MODEL.DK_CAMJONESDOOR, -837.134, -901.672, 12.03, 0.0 },
    { MODEL.DTS_GS_LIFTDOORL, -559.476, 783.107, 23.279 },
    { MODEL.DTS_GS_LIFTDOORR, -559.476, 781.34, 23.279 },
    { MODEL.DTS_GS_LIFTDOORL, -553.563, 788.895, 97.917 },
    { MODEL.DTS_GS_LIFTDOORR, -553.563, 787.127, 97.917 },
    { MODEL.DTS_SPOT_A, -354.531, 989.975, 45.8, nil, 160.0, 160.0 },
    { MODEL.DTS_SOAPYTITWANK_A, -324.797, 991.184, 71.708 },
    { MODEL.DT_GSPOT_STAIRS, -573.897, 1374.25, 15.657 },
    { MODEL.DT_GSPOT_STAIRS, -367.067, 913.038, 16.058, nil, 157.0, 157.0 },
    { MODEL.OD_CELLDOOR02, 384.098, -505.893, 9.68, 0.0, nil, nil, 12 },
    { MODEL.CI_JETYGATESCLOSED, -116.738, 1027.729, 11.34 },
    { MODEL.NHAITPLATDR, -981.114, 265.419, 8.939 },
    { MODEL.NHAITPLATDRR, -981.114, 267.607, 8.937 },
    { MODEL.SPAD_DR_CLOSED1, 465.375, 30.336, 33.181 },
    { MODEL.SPAD_DR_CLOSED2, 465.375, 30.336, 33.181 },
    { MODEL.SPAD_DR_CLOSED3, 464.663, 30.336, 23.881 },
    { MODEL.PH_BUILD_DR_CLOSED, 569.925, 52.0, 14.616, nil, 270.0, 270.0 },
    { MODEL.ELECTRICGATE, -973.664, -519.65, 10.092, 98.5 },
    { MODEL.ICEDOOR, -866.689, -572.095, 12.173 },
    { MODEL.DTS_BBDOOR, -598.017, 651.207, 12.025 },
    { MODEL.GOLF_GATESCLOSED, 107.671, 227.729, 20.634 },
    { MODEL.PRINTDOOOR, -1063.7729, -278.932, 13.024 },
    { MODEL.UNROCKETED_WIN1, -899.851, -341.061, 14.318, nil, nil, nil, 3 },
    { MODEL.BNK_GRILL01, -899.214, -333.656, 21.233, nil, nil, nil, 3, false, false },
    { MODEL.BNK_GRILL01, -899.214, -348.466, 21.233, nil, nil, nil, 3, false, false },
    { MODEL.BNK_GRILL01, -907.307, -336.618, 23.987, nil, nil, nil, 3, false, false },
    { MODEL.BNK_GRILL01, -907.307, -345.504, 23.987, nil, nil, nil, 3, false, false },
    { MODEL.BNK_GRILL01, -915.401, -336.6184, 23.987, nil, nil, nil, 3, false, false },
    { MODEL.BNK_GRILL01, -915.401, -345.5, 23.987, nil, nil, nil, 3, false, false },
}
for _, object in ipairs(INITIAL_OBJECTS) do
    placeObject(object[1], object[2], object[3], object[4],
        object[5], object[6], object[7], object[8], object[9],
        object[10])
end

-- lines 1978-2313: the car generators. model, x, y, z, angle, the two colours,
-- force spawn, alarm, door lock, the two delays, and the switch value.
local INITIAL_GENERATORS = {
    { 175, -401.2715, -534.6655, 11.7534, 149.2032, 8, 8, 0, 50, 0, 0, 10000, 101 },
    { 236, -870.4673, -717.2427, 10.1069, 94.1213, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 201, -865.2949, 1158.359, 9.8204, 2.347, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 185, -1034.889, -1452.775, 10.7, 248.8739, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 203, 403.0317, -178.5811, 5.7, 350.0462, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 203, 231.0536, -130.1794, 5.7, 357.5423, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 217, -853.6609, 1353.785, 68.6104, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 160, -69.2982, 72.6166, 5.7, 104.6175, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 184, 237.4778, 302.2366, 5.7, 86.2011, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 138, -1268.25, 83.833, 10.4182, 179.549, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 158, -870.2545, -353.9059, 10.0475, 357.8359, -1, -1, 0, 0, 70, 0, 10000, 101 },
    { 161, -1184.36, -1312.62, 13.7274, 64.6821, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 163, -1709.024, -287.6807, 13.8276, 0.0, -1, -1, 0, 0, 10, 0, 10000, 101 },
    { 163, -1742.649, -214.2183, 13.8276, 102.0596, -1, -1, 0, 0, 30, 0, 10000, 101 },
    { 200, -1701.3719, -234.7718, 13.8276, 87.8929, 43, 72, 0, 0, 0, 0, 10000, 101 },
    { 135, -1033.2111, -856.8564, 12.0452, 210.278, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 235, -1131.4, 1236.6, 8.4, 241.0, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 234, -1115.4, 1265.1, 8.4, 238.0, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 199, -569.1451, 851.0923, 22.8402, 88.2256, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 199, 28.4463, -1311.761, 16.4712, 0.0, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 199, 375.845, 332.9194, 11.5155, 0.0, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 199, -886.5938, 236.5693, 13.9773, 180.0, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 197, 242.6, -1274.6, 10.0, 165.0, 6, 1, 0, 0, 0, 0, 10000, 101 },
    { -1, 11.5, -1382.0, 9.6, 261.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 19.8, -991.8, 9.7, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -6.4, -991.3, 9.7, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 12.8, -1015.1, 9.7, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -35.7, -1013.6, 9.7, 0.0, -1, -1, 0, 20, 0, 0, 10000, 101 },
    { -1, 81.3, -871.8, 9.7, 57.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 191, -7.1, -1205.1, 9.6, 181.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 204, 37.9, -1320.4, 9.6, 355.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 169, 127.0, -1158.0, 32.0, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 191, 507.4, -308.8, 12.8, 176.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 159, 19.8, -1246.9, 10.1, 0.0, -1, -1, 0, 70, 0, 0, 10000, 101 },
    { 189, 307.9, 1254.6, 27.5, 180.5, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 277.4, -1175.3, 11.0, 350.0, -1, -1, 0, 30, 0, 0, 10000, 101 },
    { -1, 278.8, -1074.0, 11.0, 172.0, -1, -1, 0, 30, 0, 0, 10000, 101 },
    { -1, 365.3, -837.9, 11.0, 335.0, -1, -1, 0, 60, 0, 0, 10000, 101 },
    { -1, 237.2, -1377.5, 10.9, 170.0, -1, -1, 0, 50, 0, 0, 10000, 101 },
    { 192, 127.4, -818.5, 9.5, 250.6, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 192, 382.2, -632.8, 11.0, 9.9, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 235.7, -893.3, 11.0, 150.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 150.6, -995.6, 11.0, 353.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 122.3, -1107.7, 9.7, 175.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 136, -313.4, -1236.4, 5.0, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 182, -328.4, -1317.7, 5.0, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 183, -286.8, -1353.1, 5.0, 90.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 214, -314.0, -1318.3, 5.0, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 192, 376.9, 477.0, 11.2, 282.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 189, 718.465, 701.3998, 12.394, 320.7776, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 191, -256.6, -1275.4, 7.4, 348.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 145, -236.6, -1374.6, 7.1, 280.3, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -168.9, -1392.2, 3.1, 280.0, -1, -1, 0, 30, 0, 0, 10000, 101 },
    { -1, -140.2, -1414.1, 3.1, 108.7, -1, -1, 0, 60, 0, 0, 10000, 101 },
    { -1, -142.1, -1373.0, 3.1, 287.3, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 187, 393.9, -1736.4, 8.8, 249.6, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 198.2, -504.9, 10.9, 90.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 128.8, -515.2, 13.1, 270.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 215.7, -418.6, 9.7, 170.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 222.7, -351.1, 9.9, 73.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 228.2, -222.2, 10.9, 250.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 456.5, 2.8, 10.0, 97.4, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 478.5, -15.9, 9.8, 99.7, -1, -1, 0, 20, 0, 0, 10000, 101 },
    { 178, 413.8, 97.7, 10.5, 301.3, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 170, 483.9, -42.8, 9.1, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 193, 301.2, 265.6, 15.3, 278.4, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 286.3, 394.4, 12.3, 265.2, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 573.0, 586.1, 12.5, 74.0, -1, -1, 0, 40, 0, 0, 10000, 101 },
    { -1, 604.4, 758.8, 12.6, 90.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 193, 388.6, 834.5, 11.9, 273.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 255.4, 1297.5, 16.5, 193.4, -1, -1, 0, 20, 0, 0, 10000, 101 },
    { -1, 552.5, 1246.8, 15.9, 88.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 555.1, 1032.6, 17.9, 9.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 563.4, 1053.6, 17.6, 98.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 430.3, 957.0, 12.3, 294.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, 309.2, 1204.4, 16.2, 91.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 173, -101.6, 1011.5, 11.5, 270.3, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 200, -36.8, 874.0, 11.1, 194.2, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 191, -6.4, 957.1, 9.4, 355.1, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 190, -141.1, 1030.4, 5.5, 180.0, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 179, 16.4, 1139.9, 18.5, 265.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 141, -363.0, -532.2, 12.0, 355.5, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 139, -394.7, -533.7, 12.0, 355.5, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 217, -391.0, -573.0, 40.0, 355.5, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 145, -221.3, -422.7, 11.2, 90.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 132, -492.8, -429.4, 10.6, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 159, -558.8, -450.7, 10.4, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 175, -678.8, -415.1, 9.5, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 130, -593.6, -318.3, 10.4, 130.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 141, -523.8, -295.8, 9.7, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 207, -388.6, -287.7, 9.6, 270.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 210, -267.0, -303.6, 9.5, 160.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 178, -350.8, -534.9, 11.4, 86.5, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 133, -751.5, -1359.4, 10.6, 69.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 143, -717.2, -1462.2, 10.3, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 170, -741.7, -1549.5, 11.5, 336.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 228, -898.9971, -1462.046, 10.94, 10.8204, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 173, -946.3, -1379.5, 11.5, 69.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 229, -947.7, -1264.1, 11.3, 164.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 223, -592.3, -1510.3, 5.0, 250.0, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 176, -576.4, -1505.2, 5.0, 250.0, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 202, -755.9, -1077.5, 5.0, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 154, 643.4, -208.1, 9.5, 33.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 216, -1003.1, 207.4, 11.0, 166.6, -1, -1, 1, 0, 0, 0, 10000, 101 },
    { 178, -1028.2, 82.2, 11.2, 171.9, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 200, -1107.6, 292.9, 11.5, 268.3, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 142, -964.94, 133.54, 8.23, 271.61, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 153, -867.6105, -572.2039, 10.1129, 277.5232, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 178, -904.2, 808.9, 10.5, 269.6, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 130, -426.0, 1412.5, 10.5, 80.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 198, -425.8, 1407.0, 9.8, 80.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 147, -872.843, 692.633, 10.997, 359.746, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 166, -592.301, 655.117, 10.06, 9.794, -1, -1, 1, 0, 0, 0, 10000, 101 },
    { 166, -589.212, 655.117, 10.06, 9.794, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 191, -596.17, 676.928, 11.271, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -756.7, 976.3, 10.4, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -803.3, 964.1, 10.4, 270.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -752.6, 1003.0, 10.4, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -781.5, 996.5, 10.4, 90.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -772.7, 1031.8, 10.4, 270.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -781.7, 1077.9, 10.4, 90.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -821.7, 563.4, 10.5, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -851.0, 581.3, 10.5, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -869.5, 533.0, 10.5, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -821.6, 499.7, 10.5, 90.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1324.5, 1137.0, 9.3, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1353.8, 1158.0, 9.3, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1444.8, 1162.7, 9.3, 160.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1543.8, 1227.0, 9.3, 30.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1562.9, 1282.4, 9.3, 98.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1587.7, 1313.8, 9.3, 87.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1568.1, 1351.0, 9.3, 261.9, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1562.7, 1406.9, 9.3, 150.1, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1445.3, 1499.0, 9.3, 20.6, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1349.1, 1503.7, 9.3, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1318.7, 1524.1, 9.3, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 218, -469.0, 1123.5, 64.7, 270.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 141, 386.0, 1227.0, 19.4, 90.0, -1, -1, 1, 80, 0, 0, 10000, 101 },
    { 173, -1377.7, -961.4, 14.4, 177.9, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 174, -1142.5, -939.3, 14.6, 89.6, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 189, -1235.171, -1235.171, 14.77, 337.839, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 215, -1414.8, -1268.1, 13.9, 40.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 215, -1474.9, -961.7, 13.9, 282.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 215, -1808.5, -1090.8, 13.9, 274.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 215, -1533.3, -805.9, 13.9, 178.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1584.2, -656.4, 14.0, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1606.5, -633.8, 14.0, 180.0, -1, -1, 0, 20, 0, 0, 10000, 101 },
    { -1, -1628.0, -667.0, 14.0, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1637.5, -624.6, 14.0, 0.0, -1, -1, 0, 30, 0, 0, 10000, 101 },
    { -1, -1659.6, -646.4, 14.0, 180.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { -1, -1706.0, -655.9, 14.0, 90.0, -1, -1, 0, 30, 0, 0, 10000, 101 },
    { -1, -1691.5, -614.8, 14.0, 0.0, -1, -1, 0, 50, 0, 0, 10000, 101 },
    { -1, -1573.3, -614.7, 14.0, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 156, 516.1, 503.1, 10.5, 0.0, -1, -1, 0, 0, 30, 0, 10000, 101 },
    { 157, 493.2045, 503.683, 10.4612, 179.9753, -1, -1, 0, 0, 40, 0, 10000, 101 },
    { 156, 355.7, -511.4, 11.6, 320.0, -1, -1, 0, 0, 30, 0, 10000, 101 },
    { 156, 372.3, -525.7, 11.6, 140.0, -1, -1, 0, 0, 30, 0, 10000, 101 },
    { 156, -855.4, -665.4, 10.6, 0.0, -1, -1, 0, 0, 30, 0, 10000, 101 },
    { 156, -844.8, -675.6, 10.6, 90.0, -1, -1, 0, 0, 30, 0, 10000, 101 },
    { 156, -665.2, 777.6, 11.0, 180.0, -1, -1, 0, 0, 10, 0, 10000, 101 },
    { 146, 472.5, 701.2, 10.5, 90.0, -1, -1, 0, 0, 10, 0, 10000, 101 },
    { 146, -111.9, -949.9, 10.2, 280.0, -1, -1, 0, 0, 10, 0, 10000, 101 },
    { 146, -776.1, 1135.1, 11.5, 0.0, -1, -1, 0, 0, 10, 0, 10000, 101 },
    { 137, -694.9, 917.3, 10.8, 270.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 210, 114.6977, 252.3439, 20.6832, 105.6803, -1, -1, 0, 0, 0, 0, 10000, 101 },
    { 141, -363.0, -532.2, 12.0, 0.0, 1, 1, 1, 0, 0, 0, 10000, 0 },
    { 188, -1003.1, 207.4, 11.0, 166.6, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 227, -614.0, 804.0, 30.0, 0.0, -1, -1, 0, 0, 0, 0, 10000, 101 },
}
putGenerators(INITIAL_GENERATORS)

-- lines 2314-2372: the health, body armour and adrenaline pickups.
-- model, type, x, y, z.
local INITIAL_PICKUPS = {
    { MODEL.HEALTH, 1, -113.2, -975.7, 10.4 },
    { MODEL.HEALTH, 15, -225.1, -1158.1, 9.1 },
    { MODEL.HEALTH, 15, 456.2, -471.4, 16.6 },
    { MODEL.HEALTH, 15, 377.4, 467.7, 11.6 },
    { MODEL.HEALTH, 1, 469.6, 697.4, 11.7 },
    { MODEL.HEALTH, 15, 385.3, 1210.9, 19.4 },
    { MODEL.HEALTH, 1, 384.3, 756.6, 11.7 },
    { MODEL.HEALTH, 15, 10.7, 1099.0, 16.6 },
    { MODEL.HEALTH, 15, 85.3, 402.7, 19.8 },
    { MODEL.HEALTH, 15, -711.7, -501.7, 11.3 },
    { MODEL.HEALTH, 15, -404.0, -588.0, 11.6 },
    { MODEL.HEALTH, 2, -406.2503, -566.4947, 19.5804 },
    { MODEL.HEALTH, 15, -478.1, 1438.5, 16.1 },
    { MODEL.HEALTH, 15, -675.0, 1263.3, 25.1 },
    { MODEL.HEALTH, 15, -821.8, 1144.8, 26.1 },
    { MODEL.HEALTH, 15, -1139.4, 55.4, 11.2 },
    { MODEL.HEALTH, 15, -1290.9, 91.9, 26.9 },
    { MODEL.HEALTH, 1, -885.4, -483.4, 13.1 },
    { MODEL.HEALTH, 15, -925.1, -638.3, 16.0 },
    { MODEL.HEALTH, 15, -692.4, -1283.8, 11.1 },
    { MODEL.HEALTH, 15, -655.1, -1506.3, 8.1 },
    { MODEL.HEALTH, 15, -1399.4, -865.9, 20.9 },
    { MODEL.HEALTH, 1, -822.6, 1137.3, 12.4 },
    { MODEL.HEALTH, 1, -851.4, -78.8, 11.5 },
    { MODEL.HEALTH, 1, -834.2, 740.6, 11.3 },
    { MODEL.BODYARMOUR, 15, 4.9, -1239.2, 19.2 },
    { MODEL.BODYARMOUR, 15, 205.7, -885.7, 12.2 },
    { MODEL.BODYARMOUR, 15, 148.8, -349.9, 8.7 },
    { MODEL.BODYARMOUR, 15, 520.2, -171.2, 13.9 },
    { MODEL.BODYARMOUR, 15, 430.8, 162.1, 11.8 },
    { MODEL.BODYARMOUR, 15, 416.1, 517.7, 11.2 },
    { MODEL.BODYARMOUR, 15, 350.2, 884.8, 25.5 },
    { MODEL.BODYARMOUR, 15, 535.3, 1214.1, 18.9 },
    { MODEL.BODYARMOUR, 15, 42.8, 951.1, 11.0 },
    { MODEL.BODYARMOUR, 15, -70.8, 510.6, 11.6 },
    { MODEL.BODYARMOUR, 15, -1695.6, -289.4, 29.7 },
    { MODEL.BODYARMOUR, 15, -567.6, 1370.36, 16.4 },
    { MODEL.BODYARMOUR, 15, -921.9, 722.9, 11.0 },
    { MODEL.BODYARMOUR, 15, -1058.9, -240.6, 18.2 },
    { MODEL.BODYARMOUR, 15, -625.5, 622.2, 11.7 },
    { MODEL.BODYARMOUR, 15, -733.5, -1294.7, 12.4 },
    { MODEL.BODYARMOUR, 15, -1177.0, -915.3, 14.9 },
    { MODEL.BODYARMOUR, 15, -1171.0, -457.4, 10.7 },
    { MODEL.ADRENALINE, 15, -37.7, -938.3, 10.5 },
    { MODEL.ADRENALINE, 15, 471.1, -444.1, 10.6 },
    { MODEL.ADRENALINE, 15, 448.6, 16.6, 11.0 },
    { MODEL.ADRENALINE, 15, 425.6, 221.1, 16.2 },
    { MODEL.ADRENALINE, 15, 428.4, 947.5, 13.2 },
    { MODEL.ADRENALINE, 1, 385.6, 752.3, 11.7 },
    { MODEL.ADRENALINE, 15, -366.6, -500.3, 11.3 },
    { MODEL.ADRENALINE, 15, -342.2, -591.5, 36.9 },
    { MODEL.ADRENALINE, 15, -381.2, 1065.2, 13.0 },
    { MODEL.ADRENALINE, 15, -730.1, 1226.3, 24.2 },
    { MODEL.ADRENALINE, 15, -1095.1, 99.4, 12.3 },
    { MODEL.ADRENALINE, 15, -967.1, -62.6, 11.0 },
    { MODEL.ADRENALINE, 15, -1022.1, -547.0, 11.2 },
    { MODEL.ADRENALINE, 15, -882.0, 111.2, 9.3 },
    { MODEL.ADRENALINE, 1, -857.1, -83.6, 11.5 },
    { MODEL.ADRENALINE, 1, -839.0, 740.6, 11.3 },
}
for _, pickup in ipairs(INITIAL_PICKUPS) do
    pickups.create(modelArg.arg("CREATE_PICKUP", pickup[1]), pickup[2],
        pickup[3], pickup[4], pickup[5])
end

-- lines 2373-2472: the 100 hidden packages, each at its place.
local COLLECTABLES = {
    { 479.6, -1718.5, 15.6 },
    { 708.4, -498.2, 12.3 },
    { -213.0, -1647.1, 13.1 },
    { -368.4, -1733.2, 11.6 },
    { -104.3, -1600.3, 10.4 },
    { -234.7, -1082.6, 13.6 },
    { 88.0, -991.7, 19.1 },
    { 205.4, -888.9, 12.1 },
    { 183.1, -652.9, 10.8 },
    { 370.9, -469.5, 13.8 },
    { 298.8, -278.5, 11.9 },
    { 321.8, -774.3, 22.8 },
    { 491.8, -45.3, 10.0 },
    { 472.8, 116.0, 11.2 },
    { 379.6, 212.9, 11.3 },
    { 290.1, 295.4, 13.5 },
    { 470.9, 1123.6, 24.5 },
    { 407.6, 1018.2, 25.3 },
    { 561.6, 1157.1, 18.9 },
    { 891.8, 873.8, 16.4 },
    { 353.7, -564.3, 56.4 },
    { 306.9, 1177.5, 17.4 },
    { 271.3, 932.9, 9.8 },
    { 328.7, 717.2, 22.8 },
    { 473.3, 16.4, 33.0 },
    { 352.5, 282.2, 19.6 },
    { 70.1, -479.6, 13.6 },
    { 53.6, -446.5, 7.6 },
    { 266.3, -249.9, 36.1 },
    { 413.9, 1217.4, 18.4 },
    { -172.4, -1341.3, 3.9 },
    { -233.1, -931.2, 9.8 },
    { 69.7, -796.6, 11.7 },
    { 107.5, -551.9, 14.7 },
    { 233.9, -132.2, 8.0 },
    { 424.5, 89.3, 11.3 },
    { 401.6, 431.1, 11.4 },
    { 193.9, 678.8, 12.9 },
    { 589.4, 36.0, 16.7 },
    { 519.9, -135.4, 35.2 },
    { -41.8, 922.4, 19.4 },
    { -16.1, 991.7, 10.9 },
    { 60.7, 916.5, 10.8 },
    { -68.9, 1124.0, 17.0 },
    { 82.7, 1113.8, 18.7 },
    { 70.5, 599.3, 14.5 },
    { 162.4, 246.4, 12.2 },
    { 43.1, -150.9, 12.2 },
    { -46.6, 257.7, 24.5 },
    { 43.4, -15.0, 17.3 },
    { -236.9, -588.1, 10.3 },
    { -519.0, -599.3, 10.3 },
    { -580.5, -422.6, 19.8 },
    { -310.4, -415.5, 10.1 },
    { -245.4, -323.8, 10.2 },
    { -246.9, 1219.5, 10.9 },
    { -451.0, 1286.6, 12.6 },
    { -764.3, 1266.0, 11.5 },
    { -1550.1, 1403.1, 8.7 },
    { -790.8, 1119.4, 9.8 },
    { -451.5, 1119.7, 61.7 },
    { -567.4, 776.1, 22.8 },
    { -898.7, 430.4, 10.9 },
    { -979.2, 266.7, 8.9 },
    { -856.3, 228.5, 12.9 },
    { -1072.5, 351.7, 11.2 },
    { -1161.6, 431.1, 11.0 },
    { -975.1, 191.9, 12.6 },
    { -1033.4, 44.0, 11.1 },
    { -994.0, -250.3, 10.7 },
    { -1104.9, -120.9, 20.1 },
    { -1131.6, -355.4, 15.0 },
    { -1195.2, -317.7, 10.9 },
    { -1093.7, -600.1, 26.0 },
    { -1179.9, -576.3, 12.0 },
    { -1018.2, -874.1, 17.9 },
    { -855.3, -631.8, 11.3 },
    { -1179.2, -718.8, 22.8 },
    { -802.9, -1184.6, 11.1 },
    { -620.8, -1342.4, 16.3 },
    { -1024.6, -1494.6, 19.4 },
    { -1090.2, -1199.2, 11.2 },
    { -829.2, -1461.0, 12.6 },
    { -1160.6, -1333.8, 14.9 },
    { -1369.3, -1255.7, 18.2 },
    { -1280.9, -1146.5, 22.2 },
    { -1773.8, -1053.2, 14.8 },
    { -1187.3, -1041.4, 14.8 },
    { -1477.3, -881.0, 32.4 },
    { -1561.8, -1059.5, 14.8 },
    { -1349.1, -1090.4, 24.5 },
    { -1567.3, -1055.5, 21.3 },
    { -1366.4, -928.0, 20.8 },
    { -1523.5, -819.1, 14.8 },
    { -1829.1, -887.6, 14.8 },
    { -1726.5, -419.2, 14.8 },
    { -1737.2, -299.2, 14.8 },
    { -1328.0, -537.1, 13.9 },
    { -1063.5, -965.5, 14.8 },
    { -1265.8, -1346.9, 29.6 },
}
for _, package in ipairs(COLLECTABLES) do
    pickups.createCollectable1(package[1], package[2], package[3])
end

-- line 2473: the one clothes box :INITIAL makes.
pickups.createClothes(-1200.3, -322.9, 10.9, 11)
local packagesRewarded = 0                  -- $461, for the PACKAGE thread

--[[--------------------------------------------------------------------------
    The main block again, line 81, after the launch at line 80.
--------------------------------------------------------------------------]]

-- lines 81-86: the two arena doors and the hot ring.
-- model, x, y, z, heading, turn target, turn by, interior,
-- collision, dynamic
local MAIN_OBJECTS_A = {
    { MODEL.DTN_STADDOORA, -1109.615, 1330.097, 20.372 },
    { MODEL.DTN_STADDOORB, -1109.615, 1331.932, 20.372 },
    { MODEL.DTHOTRING_A, -1037.08, 1340.2581, 36.552 },
}
for _, object in ipairs(MAIN_OBJECTS_A) do
    placeObject(object[1], object[2], object[3], object[4],
        object[5], object[6], object[7], object[8], object[9],
        object[10])
end

-- $9 = 0 is a scratch slot no block here reads.

-- lines 88-100: the thirteen bribe pickups (model, type, x, y, z).
local BRIBES = {
    { MODEL.BRIBE, 15, 393.9, -60.2, 11.5 },
    { MODEL.BRIBE, 15, 116.0, -1313.1, 4.4 },
    { MODEL.BRIBE, 15, 393.7, -660.6, 10.7 },
    { MODEL.BRIBE, 15, 470.7, 70.1, 10.8 },
    { MODEL.BRIBE, 15, 382.7, 364.1, 10.8 },
    { MODEL.BRIBE, 15, 422.4, 971.2, 12.1 },
    { MODEL.BRIBE, 15, 89.1, 887.4, 10.5 },
    { MODEL.BRIBE, 15, -822.7, 1304.5, 11.7 },
    { MODEL.BRIBE, 15, -900.69, 251.4, 17.1 },
    { MODEL.BRIBE, 15, -973.7, 61.0, 10.4 },
    { MODEL.BRIBE, 15, -937.9, -114.1, 17.0 },
    { MODEL.BRIBE, 15, -1015.9, -627.9, 11.2 },
    { MODEL.BRIBE, 15, -906.3, -834.0, 15.7 },
}
for _, bribe in ipairs(BRIBES) do
    pickups.create(modelArg.arg("CREATE_PICKUP", bribe[1]), bribe[2], bribe[3],
        bribe[4], bribe[5])
end

-- lines 101-116: eight more car generators, same row as above.
local MAIN_GENERATORS = {
    { 211, -1022.6, -868.6, 12.2, 175.0, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 206, -1014.1, -869.4, 12.2, 188.0, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 225, -1014.3, -868.8, 17.9, 195.0, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 224, -1023.2, -868.1, 17.9, 172.0, -1, -1, 1, 0, 0, 0, 10000, 0 },
    { 177, -379.0, -632.1, 10.2, 187.2, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 162, -1720.3, -239.6, 14.8, 92.0, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 155, -1681.2, -103.7, 14.7, 180.0, -1, -1, 0, 0, 0, 0, 10000, 0 },
    { 155, -72.4, -1607.9, 12.7, 0.0, -1, -1, 0, 0, 0, 0, 10000, 0 },
}
putGenerators(MAIN_GENERATORS)

-- lines 117-120: the two closed gates at the airport side.
-- model, x, y, z, heading, turn target, turn by, interior,
-- collision, dynamic
local MAIN_OBJECTS_B = {
    { MODEL.CI_GATESCLOSED, 11.697, 963.176, 12.258 },
    { MODEL.CI_BACKGATECLOSE, -11.853, 884.06, 13.542 },
}
for _, object in ipairs(MAIN_OBJECTS_B) do
    placeObject(object[1], object[2], object[3], object[4],
        object[5], object[6], object[7], object[8], object[9],
        object[10])
end

-- lines 121-125: the five phones.
local PHONES = {
    { 36.9039, -1023.3 },
    { 482.453, 244.221 },
    { 38.341, -1023.3 },
    { -1482.801, -825.2587 },
    { -976.7705, -530.5467 },
}
for _, phone in ipairs(PHONES) do
    script.grabPhone(phone[1], phone[2])
end

vars.setFlagSlot(87)                         -- declare_mission_flag $87

-- lines 245-276: the sixteen contact blips. Each is made and removed at once,
-- exactly as the SCM's two lines do. x, y, z, icon.
local CONTACT_BLIPS = {
    { 119.2, -826.9, 9.7, 9 },
    { 491.0, -77.7, 10.4, 8 },
    { -597.3, 652.9, 10.0, 11 },
    { -875.5, 1159.3, 10.2, 23 },
    { -1170.0, -606.9, 10.6, 14 },
    { -962.4, 143.0, 8.2, 17 },
    { -853.0, -302.0, 10.0, 30 },
    { 463.9, -58.5, 10.5, 13 },
    { -1101.1, 343.2, 10.2, 10 },
    { -69.4, 932.7, 9.9, 15 },
    { -378.5, -551.3, 18.2, 29 },
    { -1062.6, -278.8, 11.0, 24 },
    { -378.5, -551.3, 18.2, 7 },
    { 257.1, -231.7, 10.0, 4 },
    { -1003.1, 207.0, 10.0, 22 },
    { -246.6, -1360.5, 7.3, 6 },
}
for _, blip in ipairs(CONTACT_BLIPS) do
    radar.remove(spriteBlip(blip[1], blip[2], blip[3], blip[4], true))
end

-- lines 307-310: the four info pickups.
local INFO_PICKUPS = {
    { MODEL.INFO, 3, 493.5, 703.1, 12.1 },
    { MODEL.INFO, 3, -108.3, -974.4, 10.4 },
    { MODEL.INFO, 3, 508.9, 506.8, 11.3 },
    { MODEL.INFO, 3, 398.8, -469.7, 11.7 },
}
for _, pickup in ipairs(INFO_PICKUPS) do
    pickups.create(modelArg.arg("CREATE_PICKUP", pickup[1]), pickup[2],
        pickup[3], pickup[4], pickup[5])
end

-- lines 311-318: the eight locked property pickups (key, x, y, z).
local LOCKED_PROPERTIES = {
    { "PRNT_NO", -1059.6, -274.5, 11.4 },
    { "CAR_NO", -1007.3, -869.9, 12.8 },
    { "PORN_NO", 15.2, 962.6, 10.9 },
    { "ICE_NO", -864.3, -576.6, 11.0 },
    { "TAXI_NO", -1011.7, 203.9, 11.2 },
    { "BANK_NO", 487.2, -81.5, 11.4 },
    { "BOAT_NO", -685.8, -1495.6, 12.5 },
    { "STRP_NO", 99.5, -1468.5, 9.9 },
}
for _, property in ipairs(LOCKED_PROPERTIES) do
    pickups.createLockedProperty(property[2], property[3], property[4],
        property[1])
end

-- lines 319-339: the seven properties for sale (key, x, y, z, price).
local FORSALE_PROPERTIES = {
    { "NBMN_L", 428.4, 605.9, 428.4, 8000 },
    { "LNKV_L", 304.5, 376.3, 12.7, 6000 },
    { "HYCO_L", -834.8, 1306.9, 11.0, 14000 },
    { "OCHE_L", 14.0, -1500.7, 12.7, 7000 },
    { "WASH_L", 88.5, -804.7, 11.2, 3000 },
    { "VCPT_L", 531.4, 1273.7, 17.6, 2500 },
    { "SKUM_L", -560.1, 703.6, 20.5, 1000 },
}
for _, property in ipairs(FORSALE_PROPERTIES) do
    pickups.createForsaleProperty(property[2], property[3], property[4],
        property[5], property[1])
end

-- the same lines' short-range asset markers, made and removed at once.
local ASSET_MARKERS = {
    { 428.4, 605.9, 428.4, 25 },
    { 304.5, 376.3, 12.7, 25 },
    { -834.8, 1306.9, 11.0, 25 },
    { 14.0, -1500.7, 12.7, 25 },
    { 88.5, -804.7, 11.2, 25 },
    { 531.4, 1273.7, 17.6, 25 },
    { -560.1, 703.6, 20.5, 25 },
}
for _, marker in ipairs(ASSET_MARKERS) do
    radar.remove(radar.addShortRangeSpriteForContactPoint(marker[1], marker[2],
        marker[3], marker[4]))
end

-- lines 340-397: the garages. type, the two corners, the depth point, the
-- second corner's z, then rotating door, no special camera and car capacity.
local GARAGES = {
    { 5, -914.129, -1263.54, 10.706, -906.3, -1266.9, 14.421, -907.137, -1246.626 },
    { 5, -1014.341, -857.732, 6.325, -1014.341, -841.532, 10.885, -1001.315, -857.732, true },
    { 5, -886.157, -115.158, 9.992, -876.7, -119.83, 15.58, -882.699, -108.312 },
    { 5, 323.9, 427.4, 10.0, 313.9, 430.53, 15.7, 326.3, 434.5 },
    { 5, -7.55, -1253.77, 9.322, 2.64, -1253.7, 14.4, -7.55, -1261.2 },
    { 1, -1056.05, -469.668, 10.053, -1038.9659, -467.675, 14.753, -1054.074, -486.611, true },
    { 23, -823.448, -1488.083, 10.852, -842.0, -1481.0, 16.165, -834.686, -1515.899, true, true },
    { 1, -966.016, -861.529, 5.761, -966.016, -841.683, 11.273, -978.454, -861.529, true, true },
    { 19, 449.137, 340.002, 10.794, 465.43, 326.187, 14.7, 465.42, 340.002, true },
    { 4, -1163.248, -1407.282, 10.157, -1159.338, -1397.813, 16.989, -1178.292, -1400.939 },
    { 1, 303.998, 400.718, 12.025, 301.281, 410.584, 16.044, 298.697, 402.389, true, true, 1 },
    { 1, -848.225, 1303.119, 10.421, -836.832, 1307.033, 15.816, -853.657, 1318.901, nil, true, 4 },
    { 1, -825.466, 1311.499, 10.537, -817.159, 1314.355, 15.061, -828.66, 1320.791, nil, true, 2 },
    { 1, -816.37, 1314.6899, 10.582, -819.54, 1324.01, 15.061, -808.09, 1317.46, nil, true, 2 },
    { 1, 27.143, -1483.954, 9.423, 21.365, -1490.59, 12.994, 22.611, -1483.384, true, true, 1 },
    { 1, 450.136, 641.029, 10.112, 457.977, 641.029, 13.092, 450.136, 635.726, true, true, 1 },
    { 1, -981.654, -802.265, 6.325, -981.654, -821.865, 10.73, -991.127, -802.265, true, true, 2 },
    { 1, -992.416, -802.265, 6.325, -992.416, -821.865, 10.73, -1001.889, -802.265, true, true, 2 },
    { 1, -1003.771, -802.265, 6.325, -1003.771, -821.865, 10.73, -1013.244, -802.265, true, true, 2 },
    { 1, -1015.436, -802.265, 6.325, -1015.436, -821.865, 10.73, -1024.9091, -802.265, true, true, 2 },
    { 1, -362.12, -550.214, 11.722, -353.12, -550.214, 15.16, -362.12, -539.484, true, true, 2 },
}
for _, garage in ipairs(GARAGES) do
    putGarage(garage[1], garage[2], garage[3], garage[4], garage[5],
        garage[6], garage[7], garage[8], garage[9], garage[10], garage[11],
        garage[12])
end

-- lines 398-399: one more coordinate marker, made and removed at once. $328,
-- $329 and $330 are never set anywhere in this SCM, so they hold the script
-- variable's default 0: the marker is at the origin and goes at once.
radar.remove(spriteBlip(0, 0, 0, 27, false))

-- lines 400-402: two frames, then launch_mission @PICKUPS. The :PICKUPS thread
-- is one of the threads this file does not start; it is the shops' clothes
-- boxes and their per-frame logic, not part of the world setup.
wait(0)
wait(0)

-- line 403: the weather the world is given.
clock.forceWeatherNow(0)                     -- force_weather_now 0

-- lines 404-409: the player is put in his own clothes if he is alive.
if not peds.isDead(playerActor) then
    peds.undress(playerActor, "PLAYER")      -- undress_char $player_actor ...
    streaming.loadAllModelsNow()             -- load_all_models_now
    peds.dress(playerActor)                  -- dress_char $player_actor
end

-- lines 410-418: the fade in, the area, and the controls.
playback.fade(250, true)                     -- do_fade 1 250 (out)
if player.isPlaying(playerIndex) then
    world.setAreaVisible(0)                  -- set_area_visible 0
    player.setControl(playerIndex, 1)        -- set_player_control ... True
end

-- lines 419-423: the weather is released, and the car the SCM leaves at the
-- player's start is made. $338 is the handle.
clock.releaseWeather()                       -- release_weather
streaming.request(145)                       -- request_model 145
streaming.loadAllModelsNow()                 -- load_all_models_now
local startCar = vehicles.create(modelArg.arg("CREATE_CAR", 145), 72.0,
    -871.0625, 10.0625)

-- The SCM's main thread ends its setup here. Lines 424-448 are its
-- :Noname_1_4716 loop: wait a second, read the progress percentage, and once
-- give the player the suit pickup at -382.6 -585.9 with the health and armour
-- raises. A loop like that belongs to a thread that keeps running, so the world
-- is complete and this setup thread ends, as :INITIAL does.

