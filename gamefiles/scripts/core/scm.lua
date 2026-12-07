-- The script variable space the converted .scm files share.
--
-- The byte code had one variable space for every script, and the game still
-- keeps it: it is what a save holds and what the remaining scm script writes
-- while both are running. So this is not a Lua table that shadows it - it is a
-- view of the real space, and a converted mission reads the player handle the
-- running main script put there.
--
-- A slot holds either an integer or the bits of a float, and only the caller
-- knows which, so the two are separate calls instead of one table lookup.

local scm = {}

function scm.int(index)
    return cmd.getVar(index)
end

function scm.float(index)
    return cmd.getFloatVar(index)
end

function scm.setInt(index, value)
    cmd.setVar(index, value)
end

function scm.setFloat(index, value)
    cmd.setFloatVar(index, value)
end

return scm
