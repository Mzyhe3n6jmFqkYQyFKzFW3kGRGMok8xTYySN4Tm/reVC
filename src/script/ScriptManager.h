#ifndef __GTA_SCRIPTMANAGER_H__
#define __GTA_SCRIPTMANAGER_H__

// The scripts the game runs, described by scripts/manifest.toml.
//
// An entry is either a file or a folder with an entry point. A folder lets one
// script keep its own modules next to it: require("helper") from
// sys/demo/main.lua looks for sys/demo/helper.lua first, then lib/helper.lua.
class CScriptManager
{
public:
	// Reads scripts/manifest.toml without starting anything. The new game menu
	// needs the story list before a game, so it does not have to be a running
	// script to be listed.
	static void Scan(void);

	// Starts the Lua state and the system entries. This is called as soon as
	// the game is up, before the world is loaded: a script's work starts with an
	// event (Game.on) instead of at the top of the file.
	static void Load(void);

	// The world is ready and a story begins: the "init" event, then the story.
	static void BeginGame(void);

	// False when the Lua scripts own the game and the SCM runtime does not run.
	// Scripts/Scm in the ini turns the old byte code back on for comparison.
	static bool ScmEnabled(void);

	static void Unload(void);
	static bool Reload(const char *name);
	static void ReloadAll(void);

	// Story scripts: the independent campaigns a new game can be started with.
	// Exactly one of them runs; the system entries always do.
	static int32 StoryCount(void);
	static const char *StoryNameAt(int32 index);
	static const char *StoryTitleAt(int32 index);
	static const char *SelectedStory(void);
	// Picks the campaign without starting it: what the new game menu does.
	static bool SelectStory(const char *name);
	static bool StartStory(const char *name);

	static int32 Count(void);
	static const char *NameAt(int32 index);
	static const char *PathAt(int32 index);
	static const char *KindAt(int32 index);

	static void Dump(void);
};

#endif
