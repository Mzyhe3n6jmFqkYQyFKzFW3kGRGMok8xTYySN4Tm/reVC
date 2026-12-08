-- console commands.
--
-- A line typed into the console is a command: the first word picks the
-- function and everything after it is one string argument. A line the table
-- does not know is an error, not Lua - to run Lua, use the `lua` command.

local console = {}
console.commands = {}
console.order = {}

function console.register(name, help, fn)
    if fn == nil then
        fn = help
        help = ""
    end
    if console.commands[name] == nil then
        table.insert(console.order, name)
    end
    console.commands[name] = { help = help or "", fn = fn }
    return console
end

-- true when a command took the line, false when it is not a command
function console._dispatch(line)
    local name, rest = string.match(line, "^(%S+)%s*(.*)$")
    if name == nil then
        return false
    end
    local command = console.commands[name]
    if command == nil then
        return false
    end
    local ok, err = pcall(command.fn, rest)
    if not ok then
        error(tostring(err), 0)
    end
    return true
end

-- Completion for the line being typed. The word at the end is completed from
-- the command names, or from the story names after `story `; anything else has
-- nothing to offer. Returns the line with the word filled in as far as it is
-- unambiguous, and every name that matched: two or more means there was a
-- choice, and the console shows them instead of guessing.
function console._complete(line)
    local head, word = string.match(line, "^(.-)([%w_%-]*)$")
    if head == nil then
        return line, {}
    end

    -- what is already on the line decides what the last word can be
    local words = {}
    for word_ in string.gmatch(string.sub(head, 1, -2), "%S+") do
        words[#words + 1] = word_
    end

    local names
    if #words == 0 then
        names = console.order
    elseif #words == 1 and words[1] == "story" then
        names = {}
        for _, story in ipairs(game.stories()) do
            names[#names + 1] = story.name
        end
    else
        return line, {}
    end

    local matches = {}
    for _, name in ipairs(names) do
        if string.sub(name, 1, #word) == word then
            matches[#matches + 1] = name
        end
    end
    if #matches == 0 then
        return line, {}
    end

    local best = matches[1]
    for i = 2, #matches do
        local other = matches[i]
        local same = 1
        while same <= #best and same <= #other and string.sub(best, same, same) == string.sub(other, same, same) do
            same = same + 1
        end
        best = string.sub(best, 1, same - 1)
    end

    -- the only candidate also gets the space, ready for its arguments
    if #matches == 1 then
        best = best .. " "
    end

    return head .. best, matches
end

function console.list()
    local names = {}
    for _, name in ipairs(console.order) do
        names[#names + 1] = name
    end
    return names
end

console.register("lua", "lua <code> - run a line of Lua", function(arg)
    if arg == "" then
        print("lua: give it some code, e.g. lua 1+2")
        return
    end
    local result = game.eval(arg)
    if result ~= "" then
        print("< " .. result)
    end
end)

console.register("help", "help - list these commands", function()
    print("console commands:")
    for _, name in ipairs(console.order) do
        print(string.format("  %-12s %s", name, console.commands[name].help))
    end
end)

console.register("clear", "clear - empty the console", function()
    game.clearConsole()
end)

console.register("scripts", "scripts [reload [source]] - list the scripts, or reload them", function(arg)
    local what, source = arg:match("^(%S+)%s*(%S*)$")
    if what == "reload" then
        if source ~= nil and source ~= "" then
            if game.reloadScripts(source) then
                print("scripts: source " .. source .. " reloaded")
            else
                print("scripts: no source called " .. source)
            end
        else
            game.reloadScripts()
            print("scripts reloaded")
        end
        return
    end

    local sources = {}
    for _, info in ipairs(game.sources()) do
        if info.namespace then
            sources[info.source] = info.namespace ..
                (info.directory and (" -> " .. info.directory) or "")
        end
    end

    for _, info in ipairs(game.scripts()) do
        local mark = (info.kind == "story" and info.name ~= game.selectedStory()) and " (not selected)" or ""
        local ns = sources[info.source]
        print(string.format("  %-20s %-8s %-10s %s%s", info.name, info.kind, info.source,
            info.path .. (ns and (" [" .. ns .. "]") or ""), mark))
    end
end)

console.register("stories", "stories - list the story scripts", function()
    for _, story in ipairs(game.stories()) do
        local mark = story.name == game.selectedStory() and " *" or ""
        print(string.format("  %-16s %s%s", story.name, story.title, mark))
    end
end)

console.register("story", "story <name> - start a story script", function(arg)
    if arg == "" then
        print("story: name one, see `stories`")
        return
    end
    if game.startStory(arg) then
        print("story: started", arg)
    else
        print("story: no story called", arg)
    end
end)

-- The console is what the engine dispatches a typed line to, and it is not a
-- module anything requires: it goes into the shared layer where the engine and
-- the rest of the scripts see it.
mod.export("console", console)
return console
