-- the entry point of the demo folder
local helper = require("helper")        -- sys/demo/helper.lua
local util = require("util")            -- falls back to lib/util.lua
print("demo loaded", helper.value, util.version, helper.greet("world"))
