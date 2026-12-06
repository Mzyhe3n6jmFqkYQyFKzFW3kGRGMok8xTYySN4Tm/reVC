-- G is the script variable space the converted .scm files share.
--
-- The byte code had one variable space for every script, so a mission saw
-- what the main script had put there (the player index, the mission flags).
-- A Lua conversion that gave each file its own table would lose exactly that,
-- so the shared state lives here and every converted file writes to it.
G = {}
