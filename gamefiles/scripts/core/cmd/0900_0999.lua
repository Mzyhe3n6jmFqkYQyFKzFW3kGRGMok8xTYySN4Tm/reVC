-- Cmd: opcodes 900..999, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0900_0999.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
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
-- The command is already written in core/cmd.lua, so it is not repeated here:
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
cmd.ported.SAVE_INT_TO_DEBUG_FILE = true

function cmd.SAVE_FLOAT_TO_DEBUG_FILE()
end
cmd.ported.SAVE_FLOAT_TO_DEBUG_FILE = true

function cmd.SAVE_NEWLINE_TO_DEBUG_FILE()
end
cmd.ported.SAVE_NEWLINE_TO_DEBUG_FILE = true

return true
