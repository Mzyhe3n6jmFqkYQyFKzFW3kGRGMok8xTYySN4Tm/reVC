-- a second, independent campaign
local story = require("core.story")

local story = story.new("freeroam")

story:define("start", function(self)
    print("freeroam: started")
    self:wait(1000)
    self:jump("tick")
end)

story:define("tick", function(self)
    self.vars.n = (self.vars.n or 0) + 1
    print("freeroam: tick", self.vars.n)
    self:wait(2000)
    self:jump("tick")
end)

story:run("start")
