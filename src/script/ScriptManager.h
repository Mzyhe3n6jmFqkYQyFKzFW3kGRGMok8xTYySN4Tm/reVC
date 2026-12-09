#ifndef __GTA_SCRIPTMANAGER_H__
#define __GTA_SCRIPTMANAGER_H__

// The scripts the game runs, described by scripts/manifest.toml, plus one such
// file in every enabled mod (mods/<mod>/scripts/manifest.toml). The lists add
// up: the game's entries are read first, then each mod's in the order the mod
// loader applies files.
//
// An entry is either a file or a folder with an entry point. A folder lets one
// script keep its own modules next to it, and require() names them from the
// scripts folder: require("core.util") is scripts/core/util.lua,
// require("mymod.helper") is scripts/mymod/helper.lua. A mod's require only
// sees the files that mod brought; the game's own scripts, or another mod's,
// are reached with mod.require(namespace, name).
//
// Every entry belongs to a source: "game", or the mod folder it came from. Its
// identity is the entry name for the game ("vice") and "mod/name" for a mod,
// which is what a thread is called and what a reload is asked for.
class CScriptManager {
public:
  // Reads the manifests without starting anything. The new game menu needs
  // the story list before a game, so it does not have to be a running script
  // to be listed.
  static void Scan(void);

  // Starts the Lua state and the system entries. This is called as soon as
  // the game is up, before the world is loaded: a script's work starts with an
  // event (game.on) instead of at the top of the file.
  static void Load(void);

  // The world is ready and a story begins: the "init" event, then the story.
  static void BeginGame(void);

  // False when the Lua scripts own the game and the SCM runtime does not run.
  // Scripts/Scm in the ini turns the old byte code back on for comparison.

  static void Unload(void);
  static bool Reload(const char *name);
  static void ReloadAll(void);
  // After a Lua panic (LuaVM.cpp): the state is unusable, and the thread and
  // hook lists lived in it, so it is closed before anything is called on it and
  // the scripts are started again from the files.
  static void Recover(void);

  // Reloads one mod's scripts and leaves the game and the other mods alone:
  // its threads stop, its hooks and its modules go, and its entries run
  // again. The game's own source is ReloadAll, so "game" is refused here.
  static bool ReloadSource(const char *source);

  // Story scripts: the independent campaigns a new game can be started with.
  // Exactly one of them runs; the system entries always do.
  static int32 StoryCount(void);
  static const char *StoryNameAt(int32 index);
  static const char *StoryTitleAt(int32 index);
  static const char *SelectedStory(void);
  // Picks the campaign without starting it: what the new game menu does.
  // Takes an identity ("vice", "mymod/main"), or a bare name when only one
  // story has it.
  static bool SelectStory(const char *name);
  static bool StartStory(const char *name);

  static int32 Count(void);
  static const char *NameAt(int32 index);
  static const char *PathAt(int32 index);
  static const char *KindAt(int32 index);
  static const char *SourceAt(int32 index);
  static const char *NamespaceAt(int32 index);

  // The sources a mod's mod.require can name, as the manifests declared them.
  static int32 SourceCount(void);
  static const char *SourceNameAt(int32 index);
  static const char *SourceNamespaceAt(int32 index);
  static const char *SourceDirectoryAt(int32 index);

  static void Dump(void);
};

#endif
