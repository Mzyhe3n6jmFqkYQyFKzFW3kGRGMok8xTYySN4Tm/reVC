-- The core modules, loaded once at boot.
--
-- Each of them exports its table into the shared layer (mod.export) as it
-- loads, so a script of any source can use `mission`, `campaign`, `vars`, ...
-- without requiring it. Loading them here instead of on first use is what
-- makes the shared layer complete before the first script of the game or of a
-- mod runs; a module is only tables and functions, so nothing happens until
-- something calls it.

require("core.util")
require("core.locals")
require("core.story")
require("core.contact")
require("core.mission")
require("core.campaign")
require("core.cutscene")
require("core.dialogue")
require("core.serialize")

-- core.text, core.vars, core.spheres, core.rects and core.vehiclechecks are
-- loaded by core.cmd, which is required before this file; core.timers comes in
-- with core.vars, which uses it for the variables the HUD shows

return true
