-- Cmd: the audio commands, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/audio.lua) and is loaded after it.

-- The mission dialogue. The opcodes number their slots from 1 and audio from
-- 0, so every call subtracts one; the line itself and the question "is it
-- over" are the engine's.
function cmd.LOAD_MISSION_AUDIO(slot, key)
    audio.preload(slot - 1, key)
end

function cmd.PLAY_MISSION_AUDIO(slot)
    audio.play(slot - 1)
end

function cmd.HAS_MISSION_AUDIO_LOADED(slot)
    return audio.loaded(slot - 1)
end

function cmd.HAS_MISSION_AUDIO_FINISHED(slot)
    return audio.finished(slot - 1)
end

function cmd.SET_MISSION_AUDIO_POSITION(slot, x, y, z)
    audio.position(slot - 1, x, y, z)
end

function cmd.CLEAR_MISSION_AUDIO(slot)
    audio.clear(slot - 1)
end
