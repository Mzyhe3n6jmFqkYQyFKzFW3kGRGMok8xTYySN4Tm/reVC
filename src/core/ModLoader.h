#ifndef __MODLOADER_H__
#define __MODLOADER_H__

#include <string>
#include <vector>

// Folder based mod loading, in the spirit of the Mod Loader plugin but built
// into the engine: everything under mods/<mod>/ is applied on top of the game
// without touching the original files. The folder is created on first run.
//
//   mods/<mod>/data/gta_vc.dat      extra IDE/IPL/COLFILE lines are merged
//                                   into the game's own list
//   mods/<mod>/data/...             replaces the game file of that path
//   mods/<mod>/models/...           dff/txd/col/ifp become loose models
//   mods/<mod>/<something>.img      an extra archive, streamed like gta3.img,
//                                   with its .dir next to it
//
// Each mod has a priority and an on/off switch, kept in mods/mods.toml:
//
//   [[mod]]
//   name = "tommys"
//   priority = 50
//   enabled = true
//
// Higher priority wins a file conflict, and at equal priority the folder name
// decides, later winning. MODS in the main menu opens a page that lists every
// mod with its switch and priority, and rescans the folder on demand.

// How many mods that page lists at once. The rows are the text keys MM01.., so
// the page that draws them and UpdateMenuText that fills them have to agree.
#define MODS_PAGE_ROWS 6

class CModLoader {
public:
  enum { MAX_MODS = 32, MAX_IMAGES = 8, DEFAULT_PRIORITY = 50 };

  static void Initialise(void);
  // Stops the folder watch, so nothing is left running while the process tears
  // down.
  static void Shutdown(void);

  // Re-reads the mod folder and the config, and applies what can be applied
  // without a level reload: file overrides and loose models.
  static void Reload(void);
  // Drops the map and data reloads a Reload just queued: the level load that
  // follows reads both from scratch, so doing it again right after would only
  // rebuild a map that was just built.
  static void CancelPendingReload(void);
  // Reloads the map in place: data files, every collision file from disk and
  // the scenes, with the player, the script and the pools left alone. This is
  // what "Reload level" does; a full restart is only needed when the IDE
  // definitions changed.
  static void RequestLevelReload(void);

  // Called once per frame: reloads when the folder changed and settled.
  static void PollReload(void);

  // Called once per frame after PollReload: reads the data files a mod
  // changed again, and rebuilds the objects of the map files it changed,
  // without a level load.
  static void ProcessMapReload(void);

  static void LoadConfig(void);
  static void SaveConfig(void);

  static int GetModCount(void);
  static const char *GetModName(int index);
  static int32 GetModPriority(int index);
  static bool GetModEnabled(int index);

  // The enabled mods in the order their files are applied, which is also the
  // order their scripts/manifest.toml files are read in.
  static int GetOrderedCount(void);
  static const char *GetOrderedName(int index);
  static const char *GetOrderedPath(int index);

  // The mod that provides this game file (a path like "scripts/core/util.lua"),
  // or nil when the game's own file is the one that is read. A mod's require
  // only accepts its own files, and asks this.
  static const char *GetFileOwner(const char *path);

  // Switches a mod and changes its priority; both are written to mods.toml and
  // applied right away, because the frontend menu calls them.
  static void SetModEnabled(int index, bool enabled);
  static void SetModPriority(int index, int32 priority);

  // Profiles, in the order the menu shows them. The first is always "default".
  static int GetProfileCount(void);
  static const char *GetProfileName(int index);
  static int GetProfileIndex(void);
  static bool SelectProfile(int index);

  // Fills the text keys of the Mods page for one page of the list. The page is
  // drawn by MenuScreensCustom.cpp, which calls this when it changes page.
  static void UpdateMenuText(int page);
  static bool IsProfileLocked(void);
  // True when a mod provides this game file; out receives its path.
  static bool Resolve(const char *path, char *out, int outSize);

  // Every mod file for a game path, in apply order, for data files that merge
  // themselves instead of replacing the whole file.
  static int GetProvidedFileCount(const char *relative);
  static const char *GetProvidedFile(const char *relative, int index);

  // A mod can list a file in its override.toml to have it parsed as the game's
  // own copy instead of merged on top of it. Only data/ files; the level file
  // is refused. Returns the winning mod's file, or nil.
  static const char *GetOverrideFile(const char *relative);

  // Level files (gta_vc.dat) that add to the game's own one.
  static int GetLevelFileCount(void);
  static const char *GetLevelFile(int index);

  // A .txt in a mod's root is its readme, in apply order. The Mod Loader
  // plugin reads data lines out of readmes; every line is returned so each
  // parser can take the ones it understands.
  static std::vector<std::string> GetReadmeLines(void);

  // Fake text files (.fxt) in apply order: the game's TEXT folder first, then
  // every mod's. All of them add up, later ones winning a key.
  static int GetTextFileCount(void);
  static const char *GetTextFile(int index);

  // Songs a mod adds to the user radio, in apply order. The game's own MP3
  // folder is found by the audio code itself; these are the mod ones, which
  // add to the same list instead of replacing anything.
  static int GetMusicFileCount(void);
  static const char *GetMusicFile(int index);

  // Data files whose parser numbers its entries by position: the game file
  // followed by every mod's copy. With nameKeyed, a mod's line is matched to
  // the game's line by the name in front of it (a line the game does not have
  // is added); without it, the lines are matched by position. commentChars is
  // the set of characters that start a comment (for example "#;"), stopLine
  // ends a file early (or nil), and the caller adds the parser's terminator.
  static bool MergeDataFile(const char *relative, const char *gamePath,
                            const char *commentChars, const char *stopLine,
                            bool nameKeyed, std::string &out);

  // Register dff/txd/col/ifp from every mod as loose streaming files.
  static void RegisterLooseFiles(void);

  // Largest loose mod file, in cd sectors. The streaming buffers are
  // allocated before any loose file is registered, so the size has to be
  // known up front or a big mod texture cannot be read at all.
  static uint32 GetLargestLooseFileSectors(void);

  // Archives a mod ships, added next to gta3.img and read once streaming is
  // ready for their directories.
  static void AddImages(void);
  static int GetImageCount(void);
};

#endif
