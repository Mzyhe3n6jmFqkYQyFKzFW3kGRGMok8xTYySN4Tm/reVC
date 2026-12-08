-- story scripts keep their position in a table, so a save can hold it and a
-- reload can put the script back where it was.
local story = {}
story.__index = story

function story.new(name)
    return setmetatable({ name = name, states = {}, state = nil, nextState = nil, vars = {} }, story)
end

function story:define(state, fn)
    self.states[state] = fn
    return self
end

-- one frame of a state: waits here and comes back where it left off
function story:wait(ms)
    wait(ms)
end

-- the next state, by name (the name is what a save stores)
function story:jump(state)
    self.nextState = state
end

function story:snapshot()
    return { script = self.name, state = self.state, vars = self.vars }
end

function story:restore(snap)
    if snap == nil then return false end
    self.vars = snap.vars or {}
    self.state = snap.state
    return self.state ~= nil and self.states[self.state] ~= nil
end

function story:run(start)
    self.state = start or self.state
    while self.state do
        local fn = self.states[self.state]
        if fn == nil then
            error(string.format("%s: no state named %q", self.name, tostring(self.state)))
        end
        self.nextState = nil
        fn(self)
        if self.nextState == nil then break end
        self.state = self.nextState
        self.nextState = nil
    end
end

-- the shared layer: a script of any source uses this without requiring it
mod.export("story", story)

return story
