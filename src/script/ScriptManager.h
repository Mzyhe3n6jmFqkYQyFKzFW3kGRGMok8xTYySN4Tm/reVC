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

	static int32 Count(void);
	static const char *NameAt(int32 index);
	static const char *PathAt(int32 index);
	static const char *KindAt(int32 index);

	static void Dump(void);
};

#endif
