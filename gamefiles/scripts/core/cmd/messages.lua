-- Cmd: the messages commands, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/messages.lua) and is loaded after it.

local text = require("core.text")

-- Each of these only sets a field on the next line, so it is the module's own
-- method. A flag arrives as 0 or 1 and text.lua reads either.
local textStyles = {
    SET_TEXT_SCALE                   = text.scale,
    SET_TEXT_COLOUR                  = text.colour,
    SET_TEXT_JUSTIFY                 = text.justify,
    SET_TEXT_CENTRE                  = text.centre,
    SET_TEXT_WRAPX                   = text.wrapX,
    SET_TEXT_CENTRE_SIZE             = text.centreSize,
    SET_TEXT_BACKGROUND              = text.background,
    SET_TEXT_BACKGROUND_COLOUR       = text.backgroundColor,
    SET_TEXT_BACKGROUND_ONLY_TEXT    = text.backgroundOnly,
    SET_TEXT_PROPORTIONAL            = text.proportional,
    SET_TEXT_FONT                    = text.font,
    SET_TEXT_DRAW_BEFORE_FADE        = text.beforeFade,
    SET_TEXT_RIGHT_JUSTIFY           = text.rightJustify,
}

for name, set in pairs(textStyles) do
    cmd[name] = function(...) return set(...) end
end

-- The text opcodes. PRINT_BIG passes a style flag and the engine takes it one
-- lower, which is why the -1 is here and not in messages.
function cmd.PRINT(key, time, pos)
    messages.print(key, time, pos)
end

function cmd.PRINT_NOW(key, time, pos)
    messages.printJump(key, time, pos)
end

function cmd.PRINT_BIG(key, time, style)
    messages.printBig(key, time, style - 1)
end

function cmd.CLEAR_PRINTS()
    messages.clear()
end

function cmd.CLEAR_THIS_PRINT(key)
    messages.clearThis(key)
end

function cmd.CLEAR_THIS_BIG_PRINT(key)
    messages.clearThisBig(key)
end

function cmd.DISPLAY_TEXT(x, y, key)
    text.display(x, y, key)
end

function cmd.DISPLAY_TEXT_WITH_NUMBER(x, y, key, number)
    text.display(x, y, key, number)
end

function cmd.DISPLAY_TEXT_WITH_2_NUMBERS(x, y, key, first, second)
    text.display(x, y, key, first, second)
end

function cmd.DISPLAY_TEXT_WITH_3_NUMBERS(x, y, key, first, second, third)
    text.display(x, y, key, first, second, third)
end

-- USE_TEXT_COMMANDS is the "are these lines per frame" switch: on is 2
-- ("always"), off leaves 1, which keeps them one more tick and falls back to 0.
function cmd.USE_TEXT_COMMANDS(on)
    text.useCommands(on ~= 0 and 2 or 1)
end

-- 484, 485 PRINT_WITH_NUMBER_BIG and PRINT_WITH_NUMBER: the arguments are the
-- byte code's own order, the number first and the position last, and the five
-- slots the text does not fill are -1, as the C++ body passed them (not the 0 a
-- left-out argument would get). The big form takes its style one lower, which
-- is PRINT_BIG's -1 in core/cmd.
function cmd.PRINT_WITH_NUMBER_BIG(key, number, time, style)
    messages.printBigWithNumber(key, time, style - 1, number,
        -1, -1, -1, -1, -1)
end

function cmd.PRINT_WITH_NUMBER(key, number, time, pos)
    messages.printWithNumber(key, time, pos, number, -1, -1, -1, -1, -1)
end

-- 536 PRINT_BIG_Q: a big message that replaces the one showing. The opcode
-- hands the engine its style one lower, which is why the -1 is here and not in
-- messages; PRINT_BIG does the same in core/cmd.
function cmd.PRINT_BIG_Q(key, time, style)
    messages.printBigJump(key, time, style - 1)
end

-- 768 PRINT_WITH_3_NUMBERS: a message with three numbers in it. The opcode's
-- arguments are the key, then the numbers, then how long it stays and its
-- position, and messages takes the time and the position first. The numbers
-- it does not use are -1 in the C++ call, not the 0 a call that leaves them
-- out would give, which is what PRINT_WITH_2_NUMBERS_BIG in the next block
-- does too.
function cmd.PRINT_WITH_3_NUMBERS(key, first, second, third, time, pos)
    messages.printWithNumber(key, time, pos, first, second, third, -1, -1, -1)
end

-- 771 PRINT_WITH_4_NUMBERS: the same call with four numbers and two -1s.
function cmd.PRINT_WITH_4_NUMBERS(key, first, second, third, fourth, time, pos)
    messages.printWithNumber(key, time, pos, first, second, third, fourth, -1, -1)
end

-- 777 PRINT_WITH_6_NUMBERS: the one that fills all six.
function cmd.PRINT_WITH_6_NUMBERS(key, first, second, third, fourth, fifth, sixth, time, pos)
    messages.printWithNumber(key, time, pos, first, second, third, fourth, fifth, sixth)
end

-- 878 PRINT_WITH_2_NUMBERS_BIG: a big message with two numbers in it. The four
-- numbers after them are the opcode's -1s, which is what the GXT substitution
-- saw for the placeholders the message does not use; messages fills the ones a
-- call leaves out with 0, so they are passed here.
function cmd.PRINT_WITH_2_NUMBERS_BIG(key, first, second, time, style)
    messages.printBigWithNumber(key, time, style - 1, first, second, -1, -1, -1, -1)
end

-- Most of this block stays a module call, because its body in
-- src/control/Script6.cpp reaches for state the Lua API has no method for
-- yet: a ped's own state (IsPedInControl, PED_DRIVING), the pad, the
-- particle system, a car's or an object's matrix, the phone, the RC buggy,
-- the credits. What is left is bookkeeping Lua can write itself.
--
-- A few of the names in this block have no body at all: their case is
-- commented out in src/control/Script6.cpp (FLASH_RADAR_BLIP, MAKE_PLAYER_SAFE,
-- INCREASE_CHAR_MONEY, WARP_CHAR_INTO_CAR_AS_PASSENGER, the two fade-in
-- flags, ...), or missing from it (IS_CAR_DOOR_CLOSED, LOAD_AND_LAUNCH_MISSION,
-- LOAD_AND_LAUNCH_MISSION_INTERNAL). Called, they fall through to the switch's
-- default and do nothing; the generated wrapper is left as it is rather than
-- written out as a no-op that would claim a body the engine does not have.

-- The text clears. CLEAR_PRINTS (cmd.lua) empties the lot; this one only
-- takes the small messages, which is the engine's own split of them.
function cmd.CLEAR_SMALL_PRINTS()
    messages.clearSmall()
end
