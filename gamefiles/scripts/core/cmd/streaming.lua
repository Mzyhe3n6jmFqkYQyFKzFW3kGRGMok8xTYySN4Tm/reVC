-- Cmd: the streaming commands, written by hand.
--
-- A function here takes the name over from the generated wrapper
-- (core/cmd/generated/streaming.lua) and is loaded after it.

local rects = require("core.rects")

-- The streaming requests. The model id is the script's own: a negative one
-- names an entry in the object table, which streaming.request resolves.
function cmd.REQUEST_MODEL(model)
    streaming.request(model)
end

function cmd.MARK_MODEL_AS_NO_LONGER_NEEDED(model)
    streaming.release(model)
end

function cmd.LOAD_ALL_MODELS_NOW()
    streaming.loadAll()
end

function cmd.HAS_MODEL_LOADED(model)
    return streaming.isLoaded(model)
end

function cmd.LOAD_SCENE(x, y, z)
    streaming.loadScene(x, y, z)
end

function cmd.DRAW_SPRITE(sprite, x, y, w, h, r, g, b, a)
    rects.sprite(sprite - 1, x, y, w, h, r, g, b, a)
end
