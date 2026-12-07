-- Cmd: opcodes 800..899, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0800_0899.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
-- Written out here: the four commands of the block whose whole body is a call
-- the Lua API already has, or two numbers and a clamp.
--
--   864 ADD_ARMOUR_TO_CHAR        ped:getArmour/setArmour around the 0..100
--                                 clamp
--   875 WARP_CHAR_INTO_CAR        ped:enterVehicle, which is the same pair of
--                                 calls (SetObjective ENTER_CAR_AS_DRIVER,
--                                 then WarpPedIntoCar)
--   878 PRINT_WITH_2_NUMBERS_BIG  messages.printBigWithNumber, with the style
--                                 handed over one lower
--   884 SET_CAMERA_BEHIND_PLAYER  playback.behindPlayer
--
-- What is still a module call, and why.
--
-- A flag on an entity that no Lua binding writes. The C++ body is one line and
-- the module method is that same body, so there is nothing to move until the
-- setter exists: 817 SET_PLAYER_NEVER_GETS_TIRED (m_bInfiniteSprint),
-- 818 SET_PLAYER_FAST_RELOAD (m_bFastReload), 823 SET_PLAYER_VISIBLE and
-- 824 SET_CHAR_VISIBLE (bIsVisible), 819 SET_CHAR_BLEEDING (bPedIsBleeding),
-- 849 SET_CHAR_STAY_IN_SAME_PLACE (bKindaStayInSamePlace, which PedAI reads),
-- 888 SET_CHAR_OBJ_STEAL_ANY_CAR and 870 SET_CHAR_OBJ_HAIL_TAXI (the objective
-- and bScriptObjectiveCompleted), 804 ANCHOR_BOAT (m_bIsAnchored). The two
-- object ones are the same story with no object handle in Lua at all, which is
-- why the block's most used command is still a module call:
-- 899 SET_OBJECT_COLLISION (bUsesCollision) and 898 SET_OBJECT_VELOCITY
-- (SetMoveSpeed with METERS_PER_SECOND_TO_GAME_SPEED).
--
-- The command needs a player by index, and the only ped Lua reaches is
-- game.player(), the player in focus, not player N: 863 ADD_ARMOUR_TO_PLAYER
-- (also needs CPlayerInfo::m_nMaxArmour for the clamp) and
-- 874 WARP_PLAYER_INTO_CAR. The ped:enterVehicle half of 874 is already there,
-- so it is one player.ped(index) away.
--
-- 883 SET_CHAR_WAIT_STATE: the wait state is CPed's own, not script state. The
-- command calls CPed::SetWaitState, which spends its whole switch on the
-- engine: IsPedInControl, a CAnimManager::BlendAnimation per state with the
-- finish and delete callbacks that lead back into CPed::FinishedWaitCB, the
-- move state and move anim, m_headingRate, m_nWaitTimer, and the special case
-- that a random ped jacking a car drops its objective. CPed::Wait then reads
-- m_nWaitState every tick and plays the matching fade-out through
-- ClearWaitState. A table of tick number and timer in Lua would be invisible to
-- all of that, so the state has to stay on the ped and the module method stays.
--
-- The rest of the block is engine work with no Lua entry point:
-- 800/801 IS_CHAR_IN_CHARS_GROUP and IS_CHAR_IN_PLAYERS_GROUP (m_leader and
-- bWaitForLeaderToComeCloser), 802/803 EXPLODE_*_HEAD (InflictDamage, a sniper
-- round to the head), 805 SET_ZONE_GROUP (the zone table), 806/807
-- START_*_FIRE (a script fire, and the handle it returns), 808
-- GET_RANDOM_CAR_OF_TYPE_IN_AREA (the vehicle pool sweep and the cleanup entry),
-- 810 HAS_RESPRAY_HAPPENED, 822 SET_FREE_RESPRAYS, 865/866 OPEN_GARAGE and
-- CLOSE_GARAGE (CGarages), 811 SET_CAMERA_ZOOM (the two camera modes' zoom
-- fields), 813 SET_CAR_RAM_CAR (CCarAI), 820 SET_CAR_FUNNY_SUSPENSION (the body
-- says "no action"; the only thing left of it is the handle check, which the
-- module call already does), 826 IS_AREA_OCCUPIED (a world cube search),
-- 846 ROTATE_OBJECT and 847 SLIDE_OBJECT (heading arithmetic plus the angled
-- collision-box sweep), 848 REMOVE_CHAR_ELEGANTLY (CharCreatedBy, bFadeOut,
-- ClearLeader, the population count), 851 UNDRESS_CHAR and 852 DRESS_CHAR,
-- 861 PLACE_OBJECT_RELATIVE_TO_CAR, 862 MAKE_OBJECT_TARGETTABLE,
-- 867 WARP_CHAR_FROM_CAR_TO_COORD (the whole exit-from-car sequence),
-- 868 SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE (the world search and the
-- invisibility swap list), 871 HAS_OBJECT_BEEN_DAMAGED (bRenderDamaged or not
-- visible), 887 CREATE_RANDOM_CHAR (the zone's ped group and the model load).
--
-- The command's case in the C++ switch is commented out, so it falls through to
-- script_assert(0) and a release build runs an unchanged nothing. An empty Lua
-- function would make that nothing permanent, so those keep the generated
-- wrapper: 809, 814, 815, 816, 821, 825, 827, 828, 829, 830, 843, 844, 845, 850,
-- 853, 854, 855, 856, 857, 858, 859, 860, 869, 872, 873, 876, 877, 879, 880,
-- 881, 882, 885, 886, 889..894, 895, 896, 897.
--
-- The command is already written in core/cmd.lua, so it is not repeated here:
-- 812 CREATE_PICKUP_WITH_AMMO and the whole text group, 831 DISPLAY_TEXT and
-- 832..842 SET_TEXT_*.

-- 864 ADD_ARMOUR_TO_CHAR: what the character has plus the amount, held between
-- 0 and 100. The three-branch form is the C++ Clamp, which passes a value that
-- is neither too low nor too high (a NaN included) through unchanged;
-- math.min/math.max would answer differently for that one value.
function cmd.ADD_ARMOUR_TO_CHAR(handle, amount)
    local ped = game.ped(handle)
    local armour = ped:getArmour() + amount
    if armour < 0.0 then
        armour = 0.0
    elseif armour > 100.0 then
        armour = 100.0
    end
    ped:setArmour(armour)
end
cmd.ported.ADD_ARMOUR_TO_CHAR = true

-- 875 WARP_CHAR_INTO_CAR: the objective then the warp, which is ped:enterVehicle
-- exactly - SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, car) followed by
-- WarpPedIntoCar(car).
function cmd.WARP_CHAR_INTO_CAR(handle, vehicle)
    game.ped(handle):enterVehicle(game.vehicle(vehicle))
end
cmd.ported.WARP_CHAR_INTO_CAR = true

-- 878 PRINT_WITH_2_NUMBERS_BIG: a big message with two numbers in it. The four
-- numbers after them are the opcode's -1s, which is what the GXT substitution
-- saw for the placeholders the message does not use; messages fills the ones a
-- call leaves out with 0, so they are passed here.
function cmd.PRINT_WITH_2_NUMBERS_BIG(key, first, second, time, style)
    messages.printBigWithNumber(key, time, style - 1, first, second, -1, -1, -1, -1)
end
cmd.ported.PRINT_WITH_2_NUMBERS_BIG = true

-- 884 SET_CAMERA_BEHIND_PLAYER: the camera behind the player it is following,
-- which is playback's own call.
function cmd.SET_CAMERA_BEHIND_PLAYER()
    playback.behindPlayer()
end
cmd.ported.SET_CAMERA_BEHIND_PLAYER = true

return true
