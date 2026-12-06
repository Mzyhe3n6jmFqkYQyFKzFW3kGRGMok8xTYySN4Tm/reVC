-- Console commands.
--
-- A line typed into the console is a command: the first word picks the
-- function and everything after it is one string argument. A line the table
-- does not know is an error, not Lua - to run Lua, use the `lua` command.

local Console = {}
Console.commands = {}
Console.order = {}

function Console.register(name, help, fn)
    if fn == nil then
        fn = help
        help = ""
    end
    if Console.commands[name] == nil then
        table.insert(Console.order, name)
    end
    Console.commands[name] = { help = help or "", fn = fn }
    return Console
end

-- true when a command took the line, false when it is not a command
function Console._dispatch(line)
    local name, rest = string.match(line, "^(%S+)%s*(.*)$")
    if name == nil then
        return false
    end
    local command = Console.commands[name]
    if command == nil then
        return false
    end
    local ok, err = pcall(command.fn, rest)
    if not ok then
        error(tostring(err), 0)
    end
    return true
end

function Console.list()
    local names = {}
    for _, name in ipairs(Console.order) do
        names[#names + 1] = name
    end
    return names
end

Console.register("lua", "lua <code> - run a line of Lua", function(arg)
    if arg == "" then
        print("lua: give it some code, e.g. lua 1+2")
        return
    end
    local result = Game.eval(arg)
    if result ~= "" then
        print("< " .. result)
    end
end)

Console.register("help", "help - list these commands", function()
    print("console commands:")
    for _, name in ipairs(Console.order) do
        print(string.format("  %-12s %s", name, Console.commands[name].help))
    end
end)

Console.register("clear", "clear - empty the console", function()
    Game.clearConsole()
end)

Console.register("scripts", "scripts [reload] - list the scripts, or reload them", function(arg)
    if arg == "reload" then
        Game.reloadScripts()
        print("scripts reloaded")
        return
    end
    for _, info in ipairs(Game.scripts()) do
        local mark = (info.kind == "story" and info.name ~= Game.selectedStory()) and " (not selected)" or ""
        print(string.format("  %-16s %-8s %s%s", info.name, info.kind, info.path, mark))
    end
end)

Console.register("stories", "stories - list the story scripts", function()
    for _, story in ipairs(Game.stories()) do
        local mark = story.name == Game.selectedStory() and " *" or ""
        print(string.format("  %-16s %s%s", story.name, story.title, mark))
    end
end)

Console.register("story", "story <name> - start a story script", function(arg)
    if arg == "" then
        print("story: name one, see `stories`")
        return
    end
    if Game.startStory(arg) then
        print("story: started", arg)
    else
        print("story: no story called", arg)
    end
end)

_G.Console = Console
return Console
