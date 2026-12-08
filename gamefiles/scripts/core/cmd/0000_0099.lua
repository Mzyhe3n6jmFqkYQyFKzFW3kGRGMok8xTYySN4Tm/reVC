-- Cmd: opcodes 0..99, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/0000_0099.lua) and is loaded after it.
-- The generated file calls the module method, this file says what the
-- command is: a few lines of arithmetic, or a shorter call.
--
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
--   * 84 GET_PLAYER_COORDINATES is already Lua in core/cmd.lua (player.coords,
--     which answers the car's position while the player is in one), so it is
--     not repeated here.
--
-- The rest of the block has no body in ProcessCommands0To99: the jumps and
-- calls (2 GOTO, 76 GOTO_IF_TRUE, 77 GOTO_IF_FALSE, 78 TERMINATE_THIS_SCRIPT,
-- 79 START_NEW_SCRIPT, 80 GOSUB, 81 RETURN) and the variables and comparisons
-- (4..75, 88..89) are written out by utils/scm2lua.py as goto, scm.setInt /
-- scm.setFloat on a slot and Lua operators, so nothing calls those opcodes.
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
cmd.ported.NOP = true

-- 1 WAIT: the byte code stopped the script for the milliseconds. That is the
-- scheduler's job now, and `wait` is its name for it - the same call
-- utils/scm2lua.py writes when it meets this opcode. The generated wrapper ran
-- the C++ body instead, which set a wake time on the one script object the
-- opcode bridge keeps and nobody reads.
function cmd.WAIT(ms)
    wait(ms)
end
cmd.ported.WAIT = true

-- 82 LINE: the case in the switch is a comment ("Something must have been
-- here") and a `return 0`; nothing reads the six numbers.
function cmd.LINE()
end
cmd.ported.LINE = true

-- WAIT is the scheduler's yield: the byte code only wrote a wake time, and the
-- Lua thread waiting is the same command.
function cmd.WAIT(ms)
    wait(ms or 0)
end
cmd.ported.WAIT = true

-- ANDOR is a marker the byte-code runner read to join conditions; the converter
-- writes `and`/`or`, so a call has nothing to join.
function cmd.ANDOR()
end
cmd.ported.ANDOR = true

-- The death and arrest report a mission can arm: core/scheduler.lua keeps the
-- flag per thread, and the wasted/busted events feed it.
function cmd.SET_DEATHARREST_STATE(on)
    scheduler.setDeatharrest(on == 1)
end
cmd.ported.SET_DEATHARREST_STATE = true

function cmd.HAS_DEATHARREST_BEEN_EXECUTED()
    return scheduler.deatharrestExecuted()
end
cmd.ported.HAS_DEATHARREST_BEEN_EXECUTED = true

return true
