-- a story script: the position is a state name, so it can be saved and reloaded
local Story = require("core.story")

local story = Story.new("main")

story:define("intro", function(self)
    print("story: intro")
    self:wait(1000)
    self:jump("tick")
end)

story:define("tick", function(self)
    self.vars.ticks = (self.vars.ticks or 0) + 1
    print("story: tick", self.vars.ticks)
    self:wait(1500)
    if self.vars.ticks >= 3 then
        self.state = nil
    else
        self:jump("tick")
    end
end)

story:run("intro")
