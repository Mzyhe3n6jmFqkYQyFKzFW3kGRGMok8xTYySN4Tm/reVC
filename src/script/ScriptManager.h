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
	static void Load(void);
	static void Unload(void);
	static bool Reload(const char *name);
	static void ReloadAll(void);

	// Story scripts: the independent campaigns a new game can be started with.
	// Exactly one of them runs; the system entries always do.
	static int32 StoryCount(void);
	static const char *StoryNameAt(int32 index);
	static const char *StoryTitleAt(int32 index);
	static const char *SelectedStory(void);
	static bool StartStory(const char *name);

	static int32 Count(void);
	static const char *NameAt(int32 index);
	static const char *PathAt(int32 index);
	static const char *KindAt(int32 index);

	static void Dump(void);
};

#endif
