-- Cmd: the opcodes a converted .scm calls.
--
-- The generated table (CmdImpl) has every opcode, calling the engine's own
-- handler. A function defined here takes the name over, so an opcode can be
-- rewritten a few at a time on top of the engine modules instead of in C++:
--
--     function Cmd.NAME(...) ... end
--
-- Anything not rewritten falls through to CmdImpl.

Cmd = setmetatable({}, { __index = CmdImpl })

-- which opcodes are not the generated ones any more, for `Cmd.ported`
Cmd.ported = {}

-- Blips are the first ported group: Radar does the work, and the two forms the
-- byte code has (a blip at a coordinate, a short range one) differ only in
-- which call is made.
function Cmd.ADD_BLIP_FOR_COORD(x, y, z)
    return Radar.addCoord(x, y, z, Radar.coord, Radar.both)
end
Cmd.ported.ADD_BLIP_FOR_COORD = true

function Cmd.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD(x, y, z, sprite)
    local blip = Radar.addShortRange(x, y, z, Radar.coord, Radar.both)
    if sprite ~= nil then
        Radar.sprite(blip, sprite)
    end
    return blip
end
Cmd.ported.ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD = true

function Cmd.ADD_SPRITE_BLIP_FOR_COORD(x, y, z, sprite)
    local blip = Radar.addCoord(x, y, z, Radar.coord, Radar.both)
    if sprite ~= nil then
        Radar.sprite(blip, sprite)
    end
    return blip
end
Cmd.ported.ADD_SPRITE_BLIP_FOR_COORD = true

function Cmd.CHANGE_BLIP_SCALE(blip, scale)
    Radar.scale(blip, scale)
end

function Cmd.CHANGE_BLIP_COLOUR(blip, colour)
    Radar.colour(blip, colour)
end

function Cmd.CHANGE_BLIP_DISPLAY(blip, display)
    Radar.display(blip, display)
end

function Cmd.DIM_BLIP(blip, brightness)
    Radar.brightness(blip, brightness)
end

function Cmd.REMOVE_BLIP(blip)
    Radar.remove(blip)
end

-- The text opcodes. PRINT_BIG passes a style flag and the engine takes it one
-- lower, which is why the -1 is here and not in Messages.
function Cmd.PRINT(key, time, pos)
    Messages.print(key, time, pos)
end
Cmd.ported.PRINT = true

function Cmd.PRINT_NOW(key, time, pos)
    Messages.printJump(key, time, pos)
end
Cmd.ported.PRINT_NOW = true

function Cmd.PRINT_BIG(key, time, style)
    Messages.printBig(key, time, style - 1)
end
Cmd.ported.PRINT_BIG = true

function Cmd.CLEAR_PRINTS()
    Messages.clear()
end
Cmd.ported.CLEAR_PRINTS = true

function Cmd.CLEAR_THIS_PRINT(key)
    Messages.clearThis(key)
end
Cmd.ported.CLEAR_THIS_PRINT = true

function Cmd.CLEAR_THIS_BIG_PRINT(key)
    Messages.clearThisBig(key)
end
Cmd.ported.CLEAR_THIS_BIG_PRINT = true
Cmd.ported.REMOVE_BLIP = true
Cmd.ported.CHANGE_BLIP_SCALE = true
Cmd.ported.CHANGE_BLIP_COLOUR = true
Cmd.ported.CHANGE_BLIP_DISPLAY = true
Cmd.ported.DIM_BLIP = true
