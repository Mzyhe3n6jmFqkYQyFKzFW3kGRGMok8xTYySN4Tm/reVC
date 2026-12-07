-- The dialogue of a cutscene, as Lua on top of Audio, Messages and Playback.
--
-- A mission used to say a line with three opcodes and two waits:
--
--   load_mission_audio 1 "INTRO1"      -- once, early
--   print_now "INTRO1" 10000 1
--   play_mission_audio 1
--   while not has_mission_audio_finished 1 do wait 0 end
--   clear_this_print "INTRO1"
--
-- which is the same thing, written once here:
--
--   Dialogue.line("INTRO1", 0)
--
-- The line's own length is the engine's: the subtitle goes up, the sound
-- plays, and the call returns when the sound is over. The next line therefore
-- cannot start on top of this one, whatever the script around it is doing.

local Dialogue = {}

local DEFAULT_TIME = 10000

-- Say one line and wait for it. `slot` is 0 or 1, the two mission-audio slots;
-- `time` is how long the subtitle may stay up when the sound is shorter.
function Dialogue.line(key, slot, time)
    slot = slot or 0
    Messages.printJump(key, time or DEFAULT_TIME, 1)
    Audio.play(slot)
    while not Audio.finished(slot) do
        wait(0)
    end
    Messages.clearPrint(key)
end

-- Load a line into a slot without playing it yet, so a cutscene can get the
-- streaming out of the way while the previous line is still playing.
function Dialogue.load(key, slot)
    Audio.preload(slot or 0, key)
end

function Dialogue.ready(slot)
    return Audio.loaded(slot or 0)
end

-- Fade out to black, do something, fade back in.
function Dialogue.duringFadeOut(ms, fn)
    Playback.fade(ms, 0)
    while Playback.fading() do
        wait(0)
    end
    fn()
    Playback.fade(ms, 1)
    while Playback.fading() do
        wait(0)
    end
end

return Dialogue
