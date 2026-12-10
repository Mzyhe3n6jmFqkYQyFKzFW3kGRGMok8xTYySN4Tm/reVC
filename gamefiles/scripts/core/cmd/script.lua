-- Cmd: the script commands, written by hand.
--
-- A function here takes the name over from the opcode table in
-- core/cmd/builtin.lua and is loaded after it.

local common = require("core.cmd.common")
local METRES_IN_FOOT, FEET_IN_METRE = common.METRES_IN_FOOT, common.FEET_IN_METRE
local missionsApi = require("core.missions")
local rects = require("core.rects")
local vars = require("core.vars")
local spheres = require("core.spheres")
local timers = require("core.timers")

-- The mission flag is the Lua side's now. The opcode used to name a slot in
-- the byte code's variable space; here it records the slot, and writing that
-- slot tells the engine (missions.setFlag) that a mission is running.
function cmd.DECLARE_MISSION_FLAG(slot)
    vars.setFlagSlot(slot)
end

function cmd.MISSION_HAS_FINISHED()
    missionsApi.releaseEntities()
    missions.endEngine()
end

-- The name a script gives itself, and stopping the scripts that carry one. The
-- byte code had a thread list keyed by that name; here it is a field on the
-- scheduler's thread, and script.start names a thread by its file.
function cmd.SCRIPT_NAME(name)
    scheduler.setName(name)
end

function cmd.TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME(name)
    scheduler.stopByName(name)
end

-- the one with a result
function cmd.GET_PROGRESS_PERCENTAGE()
    return stats.progress()
end

-- 336 DISPLAY_ONSCREEN_COUNTER / 1270 DISPLAY_NTH_ONSCREEN_COUNTER: one of the
-- counters in the corner of the screen, showing the number in `variable`. The
-- timer owns that number now (core/timers.lua) and the script keeps it in its
-- variable, so the call hands over what the variable holds and the timer follows
-- it from then on: the second argument is the display type (a number or a bar),
-- and the nth form's third is the row, from one. The string forms take the key
-- of the label.
function cmd.DISPLAY_ONSCREEN_COUNTER(variable, kind)
    timers.displayCounter(variable, vars.int(variable), kind, nil, 0)
end

function cmd.DISPLAY_ONSCREEN_COUNTER_WITH_STRING(variable, kind, text)
    timers.displayCounter(variable, vars.int(variable), kind, text, 0)
end

function cmd.DISPLAY_NTH_ONSCREEN_COUNTER(variable, kind, order)
    timers.displayCounter(variable, vars.int(variable), kind, nil, order - 1)
end

function cmd.DISPLAY_NTH_ONSCREEN_COUNTER_WITH_STRING(variable, kind, order, text)
    timers.displayCounter(variable, vars.int(variable), kind, text, order - 1)
end

-- 337 CLEAR_ONSCREEN_COUNTER: the counter showing that variable goes away.
function cmd.CLEAR_ONSCREEN_COUNTER(variable)
    timers.clearCounter(variable)
end

function cmd.ADD_SPHERE(x, y, z, radius)
    return spheres.add(x, y, z, radius)
end

function cmd.REMOVE_SPHERE(sphere)
    spheres.remove(sphere)
end

-- A sphere that is only there for this tick (the marker missions draw where
-- something has to go). The drawing is the same pass as ADD_SPHERE's.
function cmd.DRAW_SPHERE(x, y, z, radius)
    spheres.drawAt(x, y, z, radius)
end

function cmd.DRAW_RECT(x, y, w, h, r, g, b, a)
    rects.add(x, y, w, h, r, g, b, a)
end

-- What is still a module call in this block, and why:
--
--   * 3 SHAKE_CAM is CamShakeNoPos(&TheCamera, force / 1000.0f). The camera
--     has no Lua module: playback carries the fade and the fixed camera, not
--     the shake, so there is nothing to call.
--   * 83 CREATE_PLAYER is CPlayerPed::SetupPlayerPed, a special "player" model
--     request, DeactivatePlayerPed, the base-of-model offset, the space cleared
--     for the ped and ReactivatePlayerPed. The player ped's setup is not exposed
--     anywhere, so the body is the only thing that can do it.
--   * 85 SET_PLAYER_COORDINATES adds GetDistanceFromCentreOfMassToBaseOfModel
--     to the z, calls CTheScripts::ClearSpaceForMissionEntity with the ped (or
--     the car) and then moves the characters that follow the player to where
--     they belong next to him. The object API's setPosition is a bare
--     Teleport, the base-of-model offset is not reachable from Lua,
--     script.clearSpace passes no entity (ClearSpaceForMissionEntity reads one,
--     so it cannot be used here), and the follower loop reads m_numNearPeds,
--     the formation positions and a line-of-sight test.
--   * 86 IS_PLAYER_IN_AREA_2D and 87 IS_PLAYER_IN_AREA_3D are the area test
--     plus, when their last argument is set, CTheScripts::HighlightImportantArea:
--     the ground indicator a mission puts where it wants the player. The test
--     itself is the corners sorted and compared inclusively, on the ped or on
--     its car while it is in one, which Lua could do; but a body without the
--     indicator would lose a marker the missions draw, so the generated wrapper
--     stays.
--   * 84 GET_PLAYER_COORDINATES is already Lua in core/cmd (player.coords,
--     which answers the car's position while the player is in one), so it is
--     not repeated here.
--
-- The rest of the block has no body in ProcessCommands0To99: the jumps and
-- calls (2 GOTO, 76 GOTO_IF_TRUE, 77 GOTO_IF_FALSE, 78 TERMINATE_THIS_SCRIPT,
-- 79 START_NEW_SCRIPT, 80 GOSUB, 81 RETURN) and the variables and comparisons
-- (4..75, 88..89) are written out by utils/scm2lua.py as goto, vars.setInt /
-- vars.setFloat on a slot and Lua operators, so nothing calls those opcodes.
-- Two holes belong to that converter and not to this file:
--
--   * 76 GOTO_IF_TRUE is not recognised there, so it is emitted as
--     cmd.GOTO_IF_TRUE(offset). A jump target is not something a Cmd body can
--     act on, it needs an entry next to GOTO_IF_FALSE in scm2lua.
--   * 90..95 and 98..99 are the arithmetic that takes both sides from slots.
--     scm2lua has no assignment for them, so it emits a cmd call with the
--     values, and the switch has no case for them: they silently do nothing. A
--     body here could not help either, because the destination is a local slot
--     of the converted chunk (l[n]), which a Cmd function cannot write. They
--     need an entry in scm2lua's ASSIGN table.

-- 0 NOP: the body is `return 0` and nothing else.
function cmd.NOP()
end

-- 82 LINE: the case in the switch is a comment ("Something must have been
-- here") and a `return 0`; nothing reads the six numbers.
function cmd.LINE()
end

-- WAIT is the scheduler's yield: the byte code only wrote a wake time, and the
-- Lua thread waiting is the same command.
function cmd.WAIT(ms)
    wait(ms or 0)
end

-- ANDOR is a marker the byte-code runner read to join conditions; the converter
-- writes `and`/`or`, so a call has nothing to join.
function cmd.ANDOR()
end

function cmd.HAS_DEATHARREST_BEEN_EXECUTED()
    return scheduler.deatharrestExecuted()
end

-- 197 RETURN_TRUE, 198 RETURN_FALSE: the C++ cases are commented out (each was
-- one UpdateCompareFlag call), and the flag is the answer the command gives. A
-- converted script never calls them - the converter writes a bare `true` for a
-- command that is not a condition - but a hand-written one that does now gets
-- the answer instead of a nil, which is also false.
function cmd.RETURN_TRUE()
    return true
end

function cmd.RETURN_FALSE()
    return false
end

-- 362 SET_FADING_COLOUR: playback is the fade.
function cmd.SET_FADING_COLOUR(r, g, b)
    playback.fadeColour(r, g, b)
end

-- 386 DECLARE_MISSION_FLAG_FOR_CONTACT: the engine's body is empty - a
-- contact's brief id is not kept there - so the command does nothing.
function cmd.DECLARE_MISSION_FLAG_FOR_CONTACT()
end

-- The numbers below are the ones utils/opcodes.txt lists. The generated block
-- is one number ahead of them, because utils/gen_cmd_modules.py counts the
-- COMMAND_ names in ScriptCommands.h instead of reading the enum: the file it
-- writes for this range really holds 899..998, IS_ICECREAM_JINGLE_ON first and
-- CLEAR_HELP last.
--
-- Written out here: the three commands of the block whose whole body is
-- nothing at all.
--
--   935 SAVE_INT_TO_DEBUG_FILE      the C++ case is a TODO comment and a
--   936 SAVE_FLOAT_TO_DEBUG_FILE    `return 0`; the number is not written
--   937 SAVE_NEWLINE_TO_DEBUG_FILE  anywhere. NOP and LINE (block 0) are the
--                                  same nothing and are written the same way.
--
-- What is still a module call, and why.
--
-- The command is already written in core/cmd, so it is not repeated here:
-- 907 LOAD_ALL_MODELS_NOW, 932 SCRIPT_NAME, 971 LOAD_SCENE, 975..978 the
-- mission audio, 981 CLEAR_THIS_PRINT, 982 CLEAR_THIS_BIG_PRINT, 983
-- SET_MISSION_AUDIO_POSITION, the text styles 992 and 996, and the ten this
-- build's switch has no case for at all, which is why they are Lua bodies and
-- not module calls there: 909 DRAW_SPRITE, 910 DRAW_RECT, 929/956/957 the
-- spheres, 972..974 the stuck car checks, 995 SET_SPRITES_DRAW_BEFORE_FADE. The
-- audio bodies are the same engine calls with the slot counted from 0 instead
-- of 1, and the key needs no lowering there: FindMissionAudioSfx looks it up
-- with faststricmp, so the tolower loop in LOAD_MISSION_AUDIO changed nothing.
--
-- The body is one call into the engine that the Lua API does not offer, so the
-- module method is that same call and a Lua body would only put a step in
-- front of it: 906 IS_POINT_OBSCURED_BY_A_MISSION_ENTITY (the mission entity
-- cube search), 911 LOAD_SPRITE and 912/913 the texture dictionary, 916
-- PLAY_MISSION_PASSED_TUNE and 938 POLICE_RADIO_MESSAGE (DMAudio), 917
-- CLEAR_AREA and 954 CLEAR_AREA_OF_CARS (a ground height or a min/max reorder
-- around one CWorld::Clear*FromArea call, which is the part Lua has no method
-- for), 925 ADD_MOVING_PARTICLE_EFFECT and 942 REMOVE_PARTICLE_EFFECTS_IN_AREA,
-- 940 REMOVE_ROUTE, 941 SWITCH_RUBBISH, 950 SWAP_NEAREST_BUILDING_MODEL and
-- the building swap array, 963/964 the onscreen timer and counter, 965
-- CREATE_RANDOM_CAR_FOR_CAR_PARK, 979 GET_CLOSEST_CAR_NODE_WITH_HEADING, 980
-- HAS_IMPORT_GARAGE_SLOT_BEEN_FILLED, 984 ACTIVATE_SAVE_MENU, 985
-- HAS_SAVE_GAME_FINISHED, and the garage set 944, 945, 955 and 986.
--
-- One field on an engine object that no Lua method writes. The C++ body is the
-- assignment, so there is nothing to move until the setter exists: 918
-- FREEZE_ONSCREEN_TIMER (CUserDisplay::OnscnTimer.m_bDisabled), 919
-- SWITCH_CAR_SIREN and the question 899 IS_ICECREAM_JINGLE_ON
-- (m_bSirenOrAlarm), 924 SET_CAR_WATERTIGHT (bWaterTight, on a bike or a car),
-- 926 SET_CHAR_CANT_BE_DRAGGED_OUT (bDontDragMeOutCar), 930 SET_CAR_STATUS,
-- 939 SET_CAR_STRONG (bTakeLessDamage), 943 SWITCH_STREAMING
-- (ms_disableStreaming, which the opcode turns on with a 0) and 951
-- SWITCH_WORLD_PROCESSING (bProcessCutsceneOnly, the same inversion), 967
-- SET_WANTED_MULTIPLIER (the wanted's crime sensitivity), 990
-- SET_PED_DENSITY_MULTIPLIER and 991 FORCE_RANDOM_PED_TYPE (CPopulation's two
-- fields), 914 SET_OBJECT_DYNAMIC (bIsStatic and the moving list) and 908
-- ADD_TO_OBJECT_VELOCITY (AddToMoveSpeed, and the meters-per-second factor).
--
-- A field Lua reaches only through an object it cannot ask for: 931
-- IS_CHAR_MALE is m_nPedType, 994 SET_CHAR_OBJ_LEAVE_ANY_CAR is the objective
-- together with bScriptObjectiveCompleted, 993 GET_COLLECTABLE1S_COLLECTED is
-- CPlayerInfo::m_nCollectedPackages, 952 REMOVE_ALL_PLAYER_WEAPONS and 961
-- STORE_CAR_PLAYER_IS_IN_NO_SAVE want player N where Lua has only
-- game.player(), and 959 SET_EVERYONE_IGNORE_PLAYER also calls
-- StopAllLawEnforcersInTheirTracks. 970 DOES_OBJECT_EXIST is an object pool
-- lookup the object API has no reader for; 988 ADD_BLIP_FOR_PICKUP wants the
-- pickup's object and the blip colour 6 plus a scale change, and
-- radar.addEntity takes no colour and passes 5; 997 PRINT_HELP has the
-- mouse-look keys (HELP15, GUN_2A, GUN_2C, GUN_2D) to swallow and 998
-- CLEAR_HELP is CHud::SetHelpMessage(nil).
--
-- Two where a Lua body gets close and not equal.
-- 927 TURN_CAR_TO_FACE_COORD is GetATanOfXY(dx, dy) plus HALFPI plus a wrap,
-- and that function is a branch of Atan2 calls on floats: a double division, a
-- double HALFPI and math.atan answer a slightly different heading, so it wants
-- a game.atanOfXY that is the engine's own function.
-- 960 STORE_CAR_CHAR_IS_IN_NO_SAVE: ped:getVehicle() and game.handle() are the
-- in-car half, but "not in a car" is CPools::GetVehiclePool()->GetIndex(nil)
-- in the engine, an out-of-bounds read of the pool, so a Lua body would have
-- to answer -1 and change what a script sees.
--
-- The command's case in the switch is a comment, so the opcode falls through to
-- script_assert(0) and a release build runs an unchanged nothing. An empty Lua
-- function would make that nothing permanent, so those keep the generated
-- wrapper: 901 PRINT_STRING_IN_STRING_SOON, 902..905 the phone messages, 915
-- SET_CHAR_ANIM_SPEED, 920/921 SWITCH_PED_ROADS_*_ANGLED, 922/923
-- SWITCH_ROADS_*_ANGLED, 928 IS_CRANE_LIFTING_CAR, 933
-- CHANGE_GARAGE_TYPE_WITH_CAR_MODEL, 934 FIND_DRUG_PLANE_COORDINATES, 946..949,
-- 953 and 958 (the Catalina heli), 962 IS_PHONE_DISPLAYING_MESSAGE, 966
-- IS_COLLISION_IN_MEMORY, 969 IS_CAR_VISIBLY_DAMAGED, 987
-- ADD_BLIP_FOR_PICKUP_OLD and 989 ADD_SPRITE_BLIP_FOR_PICKUP.
--
-- 900 PRINT_STRING_IN_STRING_NOW is a gap that is not Lua's to fill: the body
-- needs two text keys (the line, and the line put into it) and the opcode
-- bridge hands a command one, in s_directText, so the generated wrapper gives
-- the body the last key for both. It needs an engine method that takes the two
-- keys, not a Cmd body.

-- 935..937 SAVE_*_TO_DEBUG_FILE: the C++ case is a TODO comment and a
-- `return 0`, so the command is nothing. Three bodies of nothing, the way NOP
-- and LINE in block 0 are.
function cmd.SAVE_INT_TO_DEBUG_FILE()
end

function cmd.SAVE_FLOAT_TO_DEBUG_FILE()
end

function cmd.SAVE_NEWLINE_TO_DEBUG_FILE()
end

function cmd.ARE_MEASUREMENTS_IN_METRES()
    return true
end

function cmd.CONVERT_METRES_TO_FEET(metres)
    return metres / METRES_IN_FOOT
end

-- The integer form is the same product, stored back into an int: it truncates
-- towards zero, which math.modf does and math.floor would only do above zero.
function cmd.CONVERT_METRES_TO_FEET_INT(metres)
    return (math.modf(metres * FEET_IN_METRE))
end

-- 1158 IS_PC_VERSION: the build is the PC one, and the body says so and
-- nothing else. A script asks it to choose between the platforms' branches;
-- the answer is a constant, the way ARE_MEASUREMENTS_IN_METRES is.
function cmd.IS_PC_VERSION()
    return true
end

-- 1173 GET_POSITION_OF_ANALOGUE_STICKS: the four axes of the pad the argument
-- names, in the order the command stored them. input.getPadState reads the same
-- CPad::NewState fields (keys 0..3: left X and Y, right X and Y).
function cmd.GET_POSITION_OF_ANALOGUE_STICKS(index)
    return input.getPadState(index, 0), input.getPadState(index, 1),
           input.getPadState(index, 2), input.getPadState(index, 3)
end

-- 1429 REGISTER_ODDJOB_MISSION_PASSED: the whole case, which core/cmd has
-- as stats.missionPassed alone. It is the checkpoint a passed mission takes,
-- without a name for the record: the count goes up, the time is stamped and
-- the mission's shortcut drop-off is dropped.
function cmd.REGISTER_ODDJOB_MISSION_PASSED()
    script.registerOddjobMissionPassed()
end

-- 1445 DO_2D_RECTANGLES_COLLIDE: two rectangles, each a centre with a width and
-- a height, turned into a lower and an upper edge with half the size on either
-- side of the centre, and the answer "yes" unless one rectangle is wholly past
-- the other on an axis. The comparisons keep the body's own direction (a lower
-- edge past the other's upper one) and a size is used as it comes, so a
-- negative one turns its rectangle inside out exactly as it did there. The sums
-- are Lua doubles where the body's are floats, the one difference the other box
-- tests in these blocks have as well.
function cmd.DO_2D_RECTANGLES_COLLIDE(x1, y1, w1, h1, x2, y2, w2, h2)
    local infX1, supX1 = x1 - w1 * 0.5, x1 + w1 * 0.5
    local infY1, supY1 = y1 - h1 * 0.5, y1 + h1 * 0.5
    local infX2, supX2 = x2 - w2 * 0.5, x2 + w2 * 0.5
    local infY2, supY2 = y2 - h2 * 0.5, y2 + h2 * 0.5
    return not (infY2 > supY1 or infY1 > supY2
        or infX2 > supX1 or infX1 > supX2)
end
