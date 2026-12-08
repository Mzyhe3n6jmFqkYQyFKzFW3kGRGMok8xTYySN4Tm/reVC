#ifdef _WIN32
#include <windows.h>
#endif

#include "common.h"
#include "ModLoader.h"
#include "Streaming.h"
#include "CdStream.h"
#include "FileLoader.h"
#include "FileMgr.h"
#include "Frontend.h"
#include "Pools.h"
#include "ColStore.h"
#include "Cranes.h"
#include "Text.h"
#include "HandlingMgr.h"
#include "VehicleModelInfo.h"
#include "WeaponInfo.h"
#include "PedType.h"
#include "ObjectData.h"
#include "Ped.h"
#include "ParticleMgr.h"
#include "SurfaceTable.h"
#include "Population.h"
#include "CarCtrl.h"
#include "ModelInfo.h"
#include "toml.hpp"

#include <fstream>
#include <sstream>
#include <iterator>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <algorithm>
#include <cctype>
#include <cstdio>

#define MODS_DIR "mods"
#define MODS_CONFIG "mods\\mods.toml"
#define MAX_SCAN_DEPTH 6

struct ModImage {
  std::string img;
  std::string dir;
  int32 index; // cd image number, assigned when the archive is opened
};

struct ModInfo {
  std::string name;
  std::string dir;  // relative to the game root, "mods\name"
  std::string path; // absolute, for the file map
  int32 priority;   // what is applied, after the profile
  int8 enabled;
  int32 basePriority; // what the mod table in mods.toml says
  int8 baseEnabled;
  std::string levelFile;
  std::vector<ModImage> images;
};

static ModInfo s_mods[CModLoader::MAX_MODS];
static int32 s_numMods;
static bool s_initialised;
static std::string s_root;

// The game moves the working directory around (into map folders, into the user
// files folder), so nothing here may rely on a relative path.
static std::string Rooted(const char *relative) {
  if (s_root.empty())
    return relative;
  return s_root + "\\" + relative;
}

static std::string ConfigPath(void) { return Rooted(MODS_CONFIG); }

// lowercased path relative to the mod folder -> full path
static std::unordered_map<std::string, std::string> s_files;
// lowercased file name -> full path, for requests without a directory
static std::unordered_map<std::string, std::string> s_filesByName;
static std::vector<std::string> s_levelFiles;
// readme files (.txt in a mod's root), in apply order
static std::vector<std::string> s_readmes;
// loose model files from the last scan, so a reload can notice removals
static std::vector<std::string> s_loosePaths;
// fake text files (.fxt), in apply order: the game's own folder first, then
// each mod
static std::vector<std::string> s_textFiles;
// songs a mod adds to the user radio, in apply order
static std::vector<std::string> s_musicFiles;
// data/ file a mod replaces instead of adding to it: relative -> its file,
// after the apply order, so the winning mod is the one kept
static std::unordered_map<std::string, std::string> s_override;
// path relative to the mod -> the mod that provides it, for the conflict log,
// and the same by file name for the requests that come without a directory
static std::unordered_map<std::string, std::string> s_fileOwners;
static std::unordered_map<std::string, std::string> s_fileOwnersByName;
// file patterns the active profile keeps out of the mods
static std::vector<std::string> s_ignorePatterns;
// exclusive mod names the active profile chain owns
static std::vector<std::string> s_exclusiveActive;

// -nomods / -mod <name>[=<priority>] from the command line
static bool s_noMods;
static std::string s_profile = "default";
static bool s_profileFromCommandLine;
static std::vector<std::string> s_profileNames;

// Watching the folder: a thread reports that something changed, the game picks
// it up between frames and reloads once the changes have stopped arriving.
static HANDLE s_watchThread;
static volatile LONG s_watchDirty;
static volatile LONG s_watchLastChange;
static bool s_watchEnabled = true;
static std::vector<std::string> s_onlyMods;
static std::map<std::string, int32> s_commandPriority;
// set when the frontend menu changed a mod, so a save also writes that change
// into the active profile instead of letting the profile undo it
static int32 s_menuEdited = -1;
static bool s_configDirty;

static void NormalizePath(std::string &path) {
  for (size_t i = 0; i < path.size(); i++) {
    if (path[i] == '/')
      path[i] = '\\';
    path[i] = tolower(path[i]);
  }
  while (!path.empty() &&
         (path[0] == '\\' || path[0] == ' ' || path[0] == '\t'))
    path.erase(0, 1);
  while (!path.empty() && (path.back() == ' ' || path.back() == '\t' ||
                           path.back() == '\r' || path.back() == '\n'))
    path.pop_back();
}

static bool FileExists(const std::string &path) {
  return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// Index of the mod with this name, or -1.
static int32 FindMod(const std::string &name) {
  for (int32 i = 0; i < s_numMods; i++)
    if (s_mods[i].name == name)
      return i;
  return -1;
}

// Order the enabled mods get applied in: lowest priority first, so the highest
// priority ends up on top of everything. Folder name breaks a tie.
static void GetApplyOrder(std::vector<int32> &order) {
  order.clear();
  for (int32 i = 0; i < s_numMods; i++) {
    if (s_mods[i].enabled) {
      size_t at = order.size();
      while (at > 0) {
        const ModInfo &prev = s_mods[order[at - 1]];
        bool later =
            prev.priority > s_mods[i].priority ||
            (prev.priority == s_mods[i].priority && prev.name > s_mods[i].name);
        if (!later)
          break;
        at--;
      }
      order.insert(order.begin() + at, i);
    }
  }
}

static bool WildcardMatch(const char *pattern, const char *name);

// The level file is merged into the game's own gta_vc.dat, never opened as a
// replacement, so the name it has to be found under is listed here. ModLoader
// puts it at data\gta_vc.dat, an archive unpacked over the game folder has it
// in the root, and the older map mods ship the same lines as gta_vc.dat.txt.
static const char *s_levelFileNames[] = {
    "data\\gta_vc.dat",
    "data\\gta_vc.dat.txt",
    "gta_vc.dat",
    "gta_vc.dat.txt",
};

static bool IsLevelFileName(const std::string &key) {
  for (size_t i = 0; i < sizeof(s_levelFileNames) / sizeof(s_levelFileNames[0]);
       i++)
    if (key == s_levelFileNames[i])
      return true;
  return false;
}

// True when the active profile asked for this file to be left out.
static bool IsIgnored(const std::string &key) {
  for (size_t i = 0; i < s_ignorePatterns.size(); i++)
    if (WildcardMatch(s_ignorePatterns[i].c_str(), key.c_str()))
      return true;
  return false;
}

static void ScanDirectory(ModInfo &mod, const std::string &relative,
                          int depth) {
  WIN32_FIND_DATAA found;
  std::string pattern =
      mod.path + "\\" + (relative.empty() ? "*.*" : relative + "\\*.*");
  HANDLE h = FindFirstFileA(pattern.c_str(), &found);
  if (h == INVALID_HANDLE_VALUE)
    return;

  do {
    if (strcmp(found.cFileName, ".") == 0 || strcmp(found.cFileName, "..") == 0)
      continue;
    // dot files are the archive tool's index and friends, never game data
    if (found.cFileName[0] == '.')
      continue;

    std::string child =
        relative.empty() ? found.cFileName : relative + "\\" + found.cFileName;

    if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      if (depth < MAX_SCAN_DEPTH)
        ScanDirectory(mod, child, depth + 1);
      continue;
    }

    std::string full = mod.path + "\\" + child;
    std::string key = child;
    NormalizePath(key);

    // a profile can keep a file out of a mod without editing the mod
    if (IsIgnored(key)) {
      debug("mods: %s ignores %s\n", mod.name.c_str(), key.c_str());
      continue;
    }

    // the level file is merged, not opened through this map
    if (!IsLevelFileName(key)) {
      // later mods win, so simply overwrite
      std::unordered_map<std::string, std::string>::iterator previous =
          s_fileOwners.find(key);
      if (previous != s_fileOwners.end())
        debug("mods: %s from %s replaces the one from %s\n", key.c_str(),
              mod.name.c_str(), previous->second.c_str());
      s_files[key] = full;
      s_fileOwners[key] = mod.name;

      size_t slash = key.find_last_of('\\');
      std::string name =
          slash == std::string::npos ? key : key.substr(slash + 1);
      s_filesByName[name] = full;
      s_fileOwnersByName[name] = mod.name;
    }

    size_t dot = child.find_last_of('.');
    if (dot != std::string::npos) {
      std::string ext = child.substr(dot);
      for (size_t i = 0; i < ext.size(); i++)
        ext[i] = tolower(ext[i]);
      if (ext == ".img") {
        ModImage image;
        image.img = full;
        size_t fullDot = full.find_last_of('.');
        image.dir = full.substr(0, fullDot) + ".dir";
        image.index = -1;
        if (FileExists(image.dir))
          (mod.images.push_back(image));
      }
    }
  } while (FindNextFileA(h, &found));

  FindClose(h);
}

// Drops everything that came from the folder so a rescan starts clean.
static void ClearModData(void) {
  s_files.clear();
  s_filesByName.clear();
  s_fileOwners.clear();
  s_fileOwnersByName.clear();
  s_levelFiles.clear();
  s_textFiles.clear();
  s_musicFiles.clear();
  s_readmes.clear();
  s_override.clear();
  s_ignorePatterns.clear();
}

static void ScanMods(void) {
  if (s_noMods) {
    debug("mods: -nomods, nothing is loaded\n");
    return;
  }

  WIN32_FIND_DATAA found;
  std::string pattern = Rooted(MODS_DIR "\\*");
  HANDLE h = FindFirstFileA(pattern.c_str(), &found);
  if (h == INVALID_HANDLE_VALUE)
    return;

  do {
    if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
      continue;
    if (strcmp(found.cFileName, ".") == 0 || strcmp(found.cFileName, "..") == 0)
      continue;

    // -mod only loads the named mods
    if (!s_onlyMods.empty()) {
      bool wanted = false;
      for (size_t i = 0; i < s_onlyMods.size(); i++)
        if (s_onlyMods[i] == found.cFileName)
          wanted = true;
      if (!wanted)
        continue;
    }

    int32 existing = FindMod(found.cFileName);
    if (existing >= 0) {
      // a reload: keep the settings, drop what the folder told us
      s_mods[existing].images.clear();
      continue;
    }

    if (s_numMods >= CModLoader::MAX_MODS) {
      debug("mods: too many mods, %s ignored\n", found.cFileName);
      continue;
    }

    ModInfo &mod = s_mods[s_numMods++];
    mod.name = found.cFileName;
    mod.dir = std::string(MODS_DIR) + "\\" + mod.name;
    mod.path = s_root + "\\" + mod.dir;
    mod.priority = mod.basePriority = CModLoader::DEFAULT_PRIORITY;
    mod.enabled = mod.baseEnabled = 1;

    std::map<std::string, int32>::iterator cmd =
        s_commandPriority.find(mod.name);
    if (cmd != s_commandPriority.end())
      mod.priority = mod.basePriority = cmd->second;
  } while (FindNextFileA(h, &found));

  FindClose(h);

  // folder name order, so the later folder wins at equal priority
  std::sort(s_mods, s_mods + s_numMods,
            [](const ModInfo &a, const ModInfo &b) { return a.name < b.name; });
}

// Every text file under this folder, recursive. .fxt is fake text and can live
// anywhere; .json is only read inside a folder called "text", so a mod's own
// JSON data is not mistaken for a text table.
static void CollectTextFiles(const std::string &dir,
                             std::vector<std::string> &out, int depth = 0,
                             bool inText = false) {
  size_t slash = dir.find_last_of("\\/");
  std::string base = slash == std::string::npos ? dir : dir.substr(slash + 1);
  inText = inText || _stricmp(base.c_str(), "text") == 0;

  WIN32_FIND_DATAA found;
  HANDLE h = FindFirstFileA((dir + "\\*.*").c_str(), &found);
  if (h == INVALID_HANDLE_VALUE)
    return;

  do {
    if (strcmp(found.cFileName, ".") == 0 || strcmp(found.cFileName, "..") == 0)
      continue;
    if (found.cFileName[0] == '.')
      continue;

    std::string path = dir + "\\" + found.cFileName;
    if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      if (depth < MAX_SCAN_DEPTH)
        CollectTextFiles(path, out, depth + 1, inText);
      continue;
    }

    const char *dot = strrchr(found.cFileName, '.');
    if (dot == nil)
      continue;
    if (_stricmp(dot, ".fxt") == 0)
      out.push_back(path);
    else if (_stricmp(dot, ".json") == 0 && inText)
      out.push_back(path);
  } while (FindNextFileA(h, &found));

  FindClose(h);
}

// The map is built once from these files, so a change after that only shows up
// on the next level load. The hash makes that worth a line in the log.
static uint32 s_mapDataHash;
static bool s_mapDataKnown;
// a mod reload left map data to rebuild, done at the top of the next frame
static bool s_mapReloadPending;
static bool s_levelReloadPending;
// a mod reload left data files to read again, done with the map
static bool s_dataReloadPending;

static bool IsMapFile(const std::string &key) {
  if (key.size() < 4)
    return false;
  const char *ext = key.c_str() + key.size() - 4;
  return strcmp(ext, ".ide") == 0 || strcmp(ext, ".ipl") == 0 ||
         strcmp(ext, ".col") == 0;
}

static uint32 MapDataHash(void) {
  std::vector<std::string> paths;
  for (std::unordered_map<std::string, std::string>::iterator it =
           s_files.begin();
       it != s_files.end(); ++it)
    if (IsMapFile(it->first))
      paths.push_back(it->second);
  for (size_t i = 0; i < s_levelFiles.size(); i++)
    paths.push_back(s_levelFiles[i]);
  std::sort(paths.begin(), paths.end());

  uint32 hash = 2166136261u;
  for (size_t i = 0; i < paths.size(); i++) {
    const std::string &path = paths[i];
    for (size_t c = 0; c < path.size(); c++) {
      hash ^= (unsigned char)path[c];
      hash *= 16777619u;
    }

    WIN32_FILE_ATTRIBUTE_DATA file;
    if (GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &file)) {
      hash ^= file.nFileSizeLow;
      hash *= 16777619u;
      hash ^= file.ftLastWriteTime.dwLowDateTime;
      hash *= 16777619u;
    }
  }
  return hash;
}

// override.toml in a mod root:
//
//     replace = [
//         "data/handling.cfg",
//         "data/carcols.dat",
//     ]
//
// A listed file is parsed as the game's own copy of that path instead of being
// merged on top of it, which is what a mod means when it ships a whole data
// file. Other mods that still list the path keep adding to it, and if several
// mods replace the same file the later one in apply order wins.
static void LoadOverrideFile(const ModInfo &mod) {
  std::string path = mod.path + "\\override.toml";
  if (!FileExists(path))
    return;

  toml::table config;
  try {
    config = toml::parse_file(path);
  } catch (const toml::parse_error &) {
    debug("mods: %s: override.toml does not parse\n", mod.name.c_str());
    return;
  }

  toml::array *list = config["replace"].as_array();
  if (list == nil) {
    debug("mods: %s: override.toml has no replace list\n", mod.name.c_str());
    return;
  }

  for (auto &entry : *list) {
    std::string relative = entry.value_or(std::string());
    if (relative.empty())
      continue;

    for (size_t c = 0; c < relative.size(); c++) {
      if (relative[c] == '/')
        relative[c] = '\\';
      relative[c] = (char)tolower((unsigned char)relative[c]);
    }
    while (!relative.empty() && relative[0] == '\\')
      relative.erase(0, 1);

    // A level file is special only in that the mod may keep it at the root
    // instead of data/, so look for the name the mod actually has and store
    // it under the path the level loader opens.
    if (IsLevelFileName(relative)) {
      for (size_t f = 0;
           f < sizeof(s_levelFileNames) / sizeof(s_levelFileNames[0]); f++) {
        std::string candidate = mod.path + "\\" + s_levelFileNames[f];
        if (FileExists(candidate)) {
          s_override["data\\gta_vc.dat"] = candidate;
          debug("mods: %s replaces data\\gta_vc.dat with %s\n",
                mod.name.c_str(), s_levelFileNames[f]);
          break;
        }
      }
      continue;
    }

    std::string full = mod.path + "\\" + relative;
    if (!FileExists(full)) {
      debug("mods: %s: override.toml lists %s, which the mod does not have\n",
            mod.name.c_str(), relative.c_str());
      continue;
    }

    s_override[relative] = full;
    debug("mods: %s replaces %s\n", mod.name.c_str(), relative.c_str());
  }
}

static void BuildModData(void) {
  std::vector<int32> order;
  GetApplyOrder(order);

  for (size_t n = 0; n < order.size(); n++) {
    ModInfo &mod = s_mods[order[n]];
    ScanDirectory(mod, "", 0);

    // every level file the mod has, so an archive unpacked into the root and
    // a ModLoader folder both work without the mod being reorganised
    for (size_t f = 0;
         f < sizeof(s_levelFileNames) / sizeof(s_levelFileNames[0]); f++) {
      std::string levelFile = mod.path + "\\" + s_levelFileNames[f];
      if (FileExists(levelFile)) {
        s_levelFiles.push_back(levelFile);
        debug("mods: %s adds level file %s\n", mod.name.c_str(),
              s_levelFileNames[f]);
      }
    }

    // a .txt in the mod root is its readme; the plugin reads data lines out
    // of it, and so does this engine (see GetReadmeLines)
    {
      WIN32_FIND_DATAA readme;
      std::string pattern = mod.path + "\\*.txt";
      std::string found[64];
      int count = 0;
      HANDLE h = FindFirstFileA(pattern.c_str(), &readme);

      if (h != INVALID_HANDLE_VALUE) {
        do {
          std::string name = readme.cFileName;
          std::string lower = name;
          for (size_t c = 0; c < lower.size(); c++)
            lower[c] = (char)tolower((unsigned char)lower[c]);

          if (readme.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
          // this one is a level file, not a readme
          if (lower == "gta_vc.dat.txt")
            continue;

          if (count < 64)
            found[count++] = name;
        } while (FindNextFileA(h, &readme));
        FindClose(h);
      }

      std::sort(found, found + count);
      for (int i = 0; i < count; i++) {
        s_readmes.push_back(mod.path + "\\" + found[i]);
        debug("mods: %s readme %s\n", mod.name.c_str(), found[i].c_str());
      }
    }

    LoadOverrideFile(mod);

    // in apply order, so a log reader can see which mod sits on top
    debug("mods: applying %s, priority %d\n", mod.name.c_str(), mod.priority);
  }

  // fake text: the game's own folder first, then each mod in apply order
  {
    std::vector<std::string> files;
    CollectTextFiles(Rooted("TEXT"), files);
    std::sort(files.begin(), files.end());
    s_textFiles.insert(s_textFiles.end(), files.begin(), files.end());
  }
  for (size_t n = 0; n < order.size(); n++) {
    std::vector<std::string> files;
    CollectTextFiles(s_mods[order[n]].path, files);
    std::sort(files.begin(), files.end());
    s_textFiles.insert(s_textFiles.end(), files.begin(), files.end());
  }

  // songs a mod adds to the user radio: the game's MP3 folder is scanned by
  // the audio code, these are added to the same list
  {
    s_musicFiles.clear();
    for (size_t n = 0; n < order.size(); n++) {
      WIN32_FIND_DATAA found;
      std::string dir = s_mods[order[n]].path + "\\mp3";
      HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &found);
      if (h == INVALID_HANDLE_VALUE)
        continue;
      do {
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
          continue;
        const char *dot = strrchr(found.cFileName, '.');
        if (dot == nil || _stricmp(dot, ".mp3") != 0)
          continue;
        s_musicFiles.push_back(dir + "\\" + found.cFileName);
        debug("mods: %s adds the song %s\n", s_mods[order[n]].name.c_str(),
              found.cFileName);
      } while (FindNextFileA(h, &found));
      FindClose(h);
    }
  }

  s_loosePaths.clear();
  for (std::unordered_map<std::string, std::string>::iterator it =
           s_files.begin();
       it != s_files.end(); ++it) {
    const std::string &key = it->first;
    if (key.size() < 4 || key.compare(0, 5, "data\\") == 0)
      continue;
    const char *ext = key.c_str() + key.size() - 4;
    if (strcmp(ext, ".dff") == 0 || strcmp(ext, ".txd") == 0 ||
        strcmp(ext, ".col") == 0 || strcmp(ext, ".ifp") == 0)
      s_loosePaths.push_back(it->second);
  }

  uint32 mapHash = MapDataHash();
  if (s_mapDataKnown && mapHash != s_mapDataHash)
    debug("mods: map files changed, rebuilding the map\n");
  s_mapDataHash = mapHash;
  s_mapDataKnown = true;
}

// toml++ returns a null node for a missing key; every lookup has to go through
// this or a config without that key walks into a null pointer.
template <typename T>
static bool GetValue(toml::table *table, const char *key, T *out) {
  if (table == nil)
    return false;
  toml::node *node = table->get(key);
  if (node == nil)
    return false;
  auto value = node->value<T>();
  if (!value)
    return false;
  *out = *value;
  return true;
}

// Applies the overrides of the selected profile on top of the mod table.
static void ApplyProfile(toml::table &config);

// The names the profile menu offers. "default" is the mod table itself and is
// always there; the rest come from the config, sorted.
static void CollectProfiles(toml::table *config) {
  s_profileNames.clear();
  s_profileNames.push_back("default");

  if (config != nil) {
    toml::node *profiles = config->get("profiles");
    if (profiles != nil && profiles->is_table()) {
      for (auto &entry : *profiles->as_table()) {
        std::string name(entry.first.str());
        if (name != "default")
          s_profileNames.push_back(name);
      }
    }
  }

  // a profile selected on the command line may not be in the file yet
  if (std::find(s_profileNames.begin(), s_profileNames.end(), s_profile) ==
      s_profileNames.end())
    s_profileNames.push_back(s_profile);

  std::sort(s_profileNames.begin() + 1, s_profileNames.end());
}

void CModLoader::LoadConfig(void) {
  toml::table config;
  bool parsed = true;
  try {
    config = toml::parse_file(ConfigPath());
  } catch (const toml::parse_error &) {
    parsed = false; // no config yet, every mod keeps its default
  }

  if (parsed) {
    // the selected profile can come from the command line, which wins
    if (s_profileFromCommandLine == false && config.get("profile") != nil)
      GetValue(&config, "profile", &s_profile);

    GetValue(&config, "watch", &s_watchEnabled);
  }

  CollectProfiles(parsed ? &config : nil);

  // The mod table is what the file says; the profile is applied on top of it.
  // Reset it first, so an entry removed from the file cannot linger.
  for (int32 i = 0; i < s_numMods; i++) {
    ModInfo &mod = s_mods[i];
    std::map<std::string, int32>::iterator cmd =
        s_commandPriority.find(mod.name);
    mod.basePriority = cmd != s_commandPriority.end()
                           ? cmd->second
                           : CModLoader::DEFAULT_PRIORITY;
    mod.baseEnabled = 1;
  }

  if (parsed) {
    toml::node *mods = config.get("mod");
    if (mods != nil && mods->is_array()) {
      for (toml::node &entry : *mods->as_array()) {
        toml::table *table = entry.as_table();
        if (table == nil)
          continue;

        std::string name;
        if (!GetValue(table, "name", &name))
          continue;

        int32 mod = FindMod(name);
        if (mod < 0)
          continue;

        int64_t priority;
        if (GetValue(table, "priority", &priority))
          s_mods[mod].basePriority = (int32)priority;
        bool enabled;
        if (GetValue(table, "enabled", &enabled))
          s_mods[mod].baseEnabled = enabled ? 1 : 0;
      }
    }
  }

  for (int32 i = 0; i < s_numMods; i++) {
    s_mods[i].priority = s_mods[i].basePriority;
    s_mods[i].enabled = s_mods[i].baseEnabled;
  }

  if (parsed)
    ApplyProfile(config);
}

// Folder names are matched with * and ? so a profile can name a family of mods
// (test_*) instead of every one of them.
static bool WildcardMatch(const char *pattern, const char *name) {
  while (*pattern != '\0') {
    if (*pattern == '*') {
      while (*pattern == '*')
        pattern++;
      if (*pattern == '\0')
        return true;
      for (; *name != '\0'; name++)
        if (WildcardMatch(pattern, name))
          return true;
      return false;
    }
    if (*pattern == '?') {
      if (*name == '\0')
        return false;
    } else if (tolower((unsigned char)*pattern) !=
               tolower((unsigned char)*name)) {
      return false;
    }
    pattern++;
    name++;
  }
  return *name == '\0';
}

// One list of names from a profile, applied to the switch of every mod it
// names.
static void SetModsFromList(toml::node *list, bool on, const char *profile,
                            const char *what) {
  if (list == nil || !list->is_array())
    return;

  for (toml::node &entry : *list->as_array()) {
    auto name = entry.value<std::string>();
    if (!name)
      continue;

    bool any = false;
    for (int32 i = 0; i < s_numMods; i++) {
      if (WildcardMatch(name->c_str(), s_mods[i].name.c_str())) {
        s_mods[i].enabled = on ? 1 : 0;
        any = true;
      }
    }
    if (!any)
      debug("mods: profile %s %s no mod named %s\n", profile, what,
            name->c_str());
  }
}

// A profile is a set of overrides on top of the mod table, plus a switch that
// turns everything off. It is how a mod collection gets loaded as a set without
// editing every entry by hand. Parents are applied first, so this profile can
// override everything they set.
static void ApplyProfileTable(toml::table &config, const std::string &name,
                              int depth) {
  if (depth > 8) {
    debug("mods: profile %s inherits too deeply\n", name.c_str());
    return;
  }

  toml::node *profiles = config.get("profiles");
  if (profiles == nil || !profiles->is_table())
    return;
  toml::node *node = profiles->as_table()->get(name);
  if (node == nil || !node->is_table()) {
    debug("mods: no profile named %s\n", name.c_str());
    return;
  }
  toml::table *profile = node->as_table();

  toml::node *parents = profile->get("parents");
  if (parents != nil && parents->is_array()) {
    for (toml::node &entry : *parents->as_array()) {
      auto parent = entry.value<std::string>();
      if (parent && *parent != name)
        ApplyProfileTable(config, *parent, depth + 1);
    }
  }

  bool ignoreAll = false;
  GetValue(profile, "ignore_all_mods", &ignoreAll);
  bool excludeAll = false;
  if (GetValue(profile, "exclude_all", &excludeAll))
    ignoreAll = ignoreAll || excludeAll;
  if (ignoreAll) {
    for (int32 i = 0; i < s_numMods; i++)
      s_mods[i].enabled = 0;
    debug("mods: profile %s excludes every mod\n", name.c_str());
  }

  // include is how a profile says "only these": it runs after the all-off
  // switch above, and exclude takes names back out of that list
  SetModsFromList(profile->get("include"), true, name.c_str(), "includes");
  SetModsFromList(profile->get("exclude"), false, name.c_str(), "excludes");

  // files kept out of the mods, matched against the path inside the mod
  toml::node *ignored = profile->get("ignore_files");
  if (ignored != nil && ignored->is_array()) {
    for (toml::node &entry : *ignored->as_array()) {
      auto pattern = entry.value<std::string>();
      if (!pattern)
        continue;
      std::string normalized = *pattern;
      NormalizePath(normalized);
      s_ignorePatterns.push_back(normalized);
    }
  }

  toml::node *exclusive = profile->get("exclusive_mods");
  if (exclusive != nil && exclusive->is_array()) {
    for (toml::node &entry : *exclusive->as_array()) {
      auto name = entry.value<std::string>();
      if (name)
        s_exclusiveActive.push_back(*name);
    }
  }

  toml::node *modsNode = profile->get("mods");
  if (modsNode == nil || !modsNode->is_table())
    return;

  for (auto &entry : *modsNode->as_table()) {
    int32 mod = FindMod(std::string(entry.first.str()));
    if (mod < 0)
      continue;
    toml::table *overrides = entry.second.as_table();
    if (overrides == nil)
      continue;
    int64_t priority;
    if (GetValue(overrides, "priority", &priority))
      s_mods[mod].priority = (int32)priority;
    bool enabled;
    if (GetValue(overrides, "enabled", &enabled))
      s_mods[mod].enabled = enabled ? 1 : 0;
  }
}

static bool MatchesAny(const std::vector<std::string> &patterns,
                       const std::string &name) {
  for (size_t i = 0; i < patterns.size(); i++)
    if (WildcardMatch(patterns[i].c_str(), name.c_str()))
      return true;
  return false;
}

// A mod named as exclusive by any profile is only loaded by the profiles that
// name it too, so the ones the active profile does not own are switched off.
static void ApplyExclusive(toml::table &config) {
  toml::node *profiles = config.get("profiles");
  if (profiles == nil || !profiles->is_table())
    return;

  for (auto &entry : *profiles->as_table()) {
    toml::table *profile = entry.second.as_table();
    if (profile == nil)
      continue;
    toml::node *list = profile->get("exclusive_mods");
    if (list == nil || !list->is_array())
      continue;

    for (toml::node &nameNode : *list->as_array()) {
      auto pattern = nameNode.value<std::string>();
      if (!pattern)
        continue;
      for (int32 i = 0; i < s_numMods; i++) {
        if (!WildcardMatch(pattern->c_str(), s_mods[i].name.c_str()))
          continue;
        if (MatchesAny(s_exclusiveActive, s_mods[i].name))
          continue;
        if (s_mods[i].enabled) {
          s_mods[i].enabled = 0;
          debug("mods: %s is exclusive to %s, off for %s\n",
                s_mods[i].name.c_str(), std::string(entry.first.str()).c_str(),
                s_profile.c_str());
        }
      }
    }
  }
}

static void ApplyProfile(toml::table &config) {
  s_ignorePatterns.clear();
  s_exclusiveActive.clear();
  ApplyProfileTable(config, s_profile, 0);
  ApplyExclusive(config);
  debug("mods: profile %s applied\n", s_profile.c_str());
}

// The table under this key, created when it is missing or not a table.
static toml::table *ChildTable(toml::table *parent, const char *key) {
  toml::node *node = parent->get(key);
  if (node == nil || !node->is_table()) {
    parent->insert_or_assign(key, toml::table{});
    node = parent->get(key);
  }
  return node->as_table();
}

void CModLoader::SaveConfig(void) {
  // the file is read back and only the mod table is replaced, so profiles and
  // anything else a person put in there survive a save
  toml::table config;
  try {
    config = toml::parse_file(ConfigPath());
  } catch (const toml::parse_error &) {
  }

  toml::array mods;
  for (int32 i = 0; i < s_numMods; i++) {
    toml::table entry;
    entry.insert_or_assign("name", s_mods[i].name);
    entry.insert_or_assign("priority", (int64_t)s_mods[i].basePriority);
    entry.insert_or_assign("enabled", s_mods[i].baseEnabled != 0);
    mods.push_back(std::move(entry));
  }
  config.insert_or_assign("mod", std::move(mods));
  config.insert_or_assign("profile", s_profile);

  // A change made in the menu has to survive the profile being applied again,
  // so while a profile is active the same values are written into it. The
  // section is created when the profile did not carry this mod yet.
  if (s_menuEdited >= 0 && s_menuEdited < s_numMods && s_profile != "default") {
    toml::table *profiles = ChildTable(&config, "profiles");
    toml::table *profile = ChildTable(profiles, s_profile.c_str());
    toml::table *profileMods = ChildTable(profile, "mods");
    toml::table *entry =
        ChildTable(profileMods, s_mods[s_menuEdited].name.c_str());
    entry->insert_or_assign("enabled", s_mods[s_menuEdited].enabled != 0);
    entry->insert_or_assign("priority", (int64_t)s_mods[s_menuEdited].priority);
  }
  s_menuEdited = -1;

  std::ostringstream text;
  text << "# Mod Loader. Higher priority wins a conflict; a disabled mod is "
          "not loaded.\n";
  text << "# [[mod]] is the base list, [profiles.<name>.mods.<mod>] overrides "
          "it.\n";
  text << "# A profile can also list names: include = [\"a\", \"b*\"], exclude "
          "= [\"c\"].\n";
  text << config;

  // Writing the same content again would be a change as far as the folder
  // watcher is concerned, and a reload that rewrites the config would reload
  // itself forever. Only write when something actually differs.
  {
    std::ifstream current(ConfigPath());
    if (current) {
      std::string existing((std::istreambuf_iterator<char>(current)),
                           std::istreambuf_iterator<char>());
      if (existing == text.str())
        return;
    }
  }

  std::ofstream file(ConfigPath());
  if (file)
    file << text.str();
}

// -nomods turns the loader off, -mod <name> loads only the named mods (the
// original Mod Loader takes the same arguments). Parsed from the raw command
// line because this runs before the game has looked at argv.
static void ParseCommandLine(void) {
  const char *line = GetCommandLineA();
  if (line == nil)
    return;

  std::vector<std::string> args;
  std::string current;
  bool quoted = false;
  for (const char *c = line;; c++) {
    if (*c == '"') {
      quoted = !quoted;
      continue;
    }
    if (*c == '\0' || (!quoted && (*c == ' ' || *c == '\t'))) {
      if (!current.empty()) {
        args.push_back(current);
        current.clear();
      }
      if (*c == '\0')
        break;
      continue;
    }
    current += *c;
  }

  for (size_t i = 0; i < args.size(); i++) {
    if (args[i] == "-nomods") {
      s_noMods = true;
    } else if (args[i] == "-modprof" && i + 1 < args.size()) {
      s_profile = args[++i];
      s_profileFromCommandLine = true;
    } else if (args[i] == "-mod" && i + 1 < args.size()) {
      std::string mod = args[++i];
      int32 priority = 20; // what the original gives a -mod
      size_t equals = mod.find('=');
      if (equals != std::string::npos) {
        priority = atoi(mod.c_str() + equals + 1);
        mod = mod.substr(0, equals);
      }
      s_onlyMods.push_back(mod);
      s_commandPriority[mod] = priority;
    }
  }

  if (s_noMods || !s_onlyMods.empty())
    debug("mods: command line %s%s\n", s_noMods ? "-nomods" : "-mod",
          s_noMods ? "" : " list given");
}

// Reports changes under mods/ to the main thread. ReadDirectoryChangesW blocks
// until something happens, which is fine on its own thread.
static DWORD WINAPI ModsWatchThread(LPVOID) {
  std::string path = Rooted(MODS_DIR);
  HANDLE dir =
      CreateFileA(path.c_str(), FILE_LIST_DIRECTORY,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nil,
                  OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nil);
  if (dir == INVALID_HANDLE_VALUE) {
    debug("mods: cannot watch %s\n", path.c_str());
    return 0;
  }

  char buffer[4096];
  DWORD returned;
  while (ReadDirectoryChangesW(
      dir, buffer, sizeof(buffer), TRUE,
      FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
          FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
      &returned, nil, nil)) {
    InterlockedExchange(&s_watchLastChange, (LONG)GetTickCount());
    InterlockedExchange(&s_watchDirty, 1);
  }

  CloseHandle(dir);
  return 0;
}

void CModLoader::PollReload(void) {
  if (!s_initialised || !s_watchEnabled || s_watchThread == nil)
    return;

  if (InterlockedCompareExchange(&s_watchDirty, 0, 1) == 0)
    return;

  // wait for the writes to stop: a mod being copied in is not a reload yet
  if (GetTickCount() - (DWORD)s_watchLastChange < 3000) {
    InterlockedExchange(&s_watchDirty, 1);
    return;
  }

  debug("mods: the folder changed, reloading\n");
  Reload();
}

void CModLoader::Initialise(void) {
  if (s_initialised)
    return;
  s_initialised = true;

  // the game changes the working directory, so mod paths are kept absolute
  s_root = CFileMgr::GetRootDirName();
  // GetRootDirName ends with a backslash
  if (!s_root.empty() && s_root.back() == '\\')
    s_root.pop_back();

  // the mods folder is created on demand; an installation from the old name is
  // deliberately not taken over, because the two are not the same loader and
  // having both around is more likely to confuse than to help
  CreateDirectoryA(Rooted(MODS_DIR).c_str(), nil);

  ParseCommandLine();
  ScanMods();
  LoadConfig();
  BuildModData();

  // leave the file behind the first time, so the format is discoverable
  if (!FileExists(ConfigPath()))
    SaveConfig();

  if (s_watchEnabled)
    s_watchThread = CreateThread(nil, 0, ModsWatchThread, nil, 0, nil);

  debug("mods: %d mods, %d files, %d level files, %d images, %d songs\n",
        s_numMods, (int)s_files.size(), (int)s_levelFiles.size(),
        (int)GetImageCount(), (int)s_musicFiles.size());

#ifdef CUSTOM_FRONTEND_OPTIONS
  ModsMenuRefresh();
#endif
}

void CModLoader::Reload(void) {
  if (!s_initialised)
    return;

  // paths from before the rescan: a mod file that disappeared is dropped by
  // ReloadLooseFile, one that stayed is reloaded if it changed on disk
  std::vector<std::string> before = s_loosePaths;

  // Only write the file when something changed it in the menu or a profile
  // was picked. Writing it on every reload made the folder watcher see its own
  // write and reload again three seconds later, for ever, which rebuilt the
  // map scenes every few seconds.
  if (s_configDirty || s_menuEdited >= 0) {
    SaveConfig();
    s_configDirty = false;
  }
  ClearModData();
  ScanMods();
  LoadConfig();
  BuildModData();

  // a loose model that changed is dropped from memory so the next request
  // reads the file again
  for (size_t i = 0; i < before.size(); i++)
    CStreaming::ReloadLooseFile(before[i].c_str());
  for (size_t i = 0; i < s_loosePaths.size(); i++)
    CStreaming::ReloadLooseFile(s_loosePaths[i].c_str());

  // new files get bound to their model; ones that are already bound are left
  // alone by RegisterLooseFile
  RegisterLooseFiles();

  debug("mods: reloaded, %d mods, %d files, %d level files\n", s_numMods,
        (int)s_files.size(), (int)s_levelFiles.size());

  // With no level loaded there is nothing to rebuild: the level load that
  // comes next reads the data files and the map itself. Setting the flags
  // there makes them fire again right after that load, rebuilding a map that
  // was just built.
  if (CPools::GetPtrNodePool() != nil) {
    // the map is rebuilt at the top of the next frame, after the file map
    // and the loose models are in place
    s_mapReloadPending = true;
    // and the data files are read again, so a changed handling.cfg or .fxt
    // does not wait for the next level load
    s_dataReloadPending = true;
  }

#ifdef CUSTOM_FRONTEND_OPTIONS
  ModsMenuRefresh();
#endif
}

void CModLoader::CancelPendingReload(void) {
  s_mapReloadPending = false;
  s_dataReloadPending = false;
}

void CModLoader::RequestLevelReload(void) {
  s_mapReloadPending = true;
  s_dataReloadPending = true;
  s_levelReloadPending = true;
}

// The data files a mod can change are read again on a reload. They are parsed
// once when the level loads, so without this an edit to handling.cfg or a .fxt
// only shows up after a level load. The order is the level load's order: the
// definitions first, then the text on top of the GXT.
static void ReloadModData(void) {
  mod_HandlingManager.LoadHandlingData();
  CVehicleModelInfo::LoadVehicleColours();
  CWeaponInfo::LoadWeaponData();
  CPedType::ReloadPedData();
  CPedStats::LoadPedStats();
  CObjectData::Initialise("DATA\\OBJECT.DAT");
  CPed::LoadFightData();
  CSurfaceTable::Initialise("DATA\\SURFACE.DAT");
  mod_ParticleSystemManager.LoadParticleData();

  // the GXT a mod replaced, and every .fxt/.json on top of it. Load unloads
  // the table itself, and that includes the mission table a running mission
  // needs, so remember it and put it back.
  char missionText[8];
  TheText.GetNameOfLoadedMissionText(missionText);
  TheText.Load();
  if (missionText[0] != '\0')
    TheText.LoadMissionText(missionText);

  debug("mods: data files reloaded\n");
}

// Both tables hold model ids and are filled from files. An entry that is not a
// model means something wrote over the table, and logging it after every step
// of a reload says which step did it.
static const char *FindBadModelTableEntry(void) {
  static char buf[96];

  for (int c = 0; c < CCarCtrl::TOTAL_CUSTOM_CLASSES; c++)
    for (int i = 0; i < CCarCtrl::TotalNumOfCarsOfRating[c]; i++) {
      int32 id = CCarCtrl::CarArrays[c][i];
      if (id < 0 || id >= MODELINFOSIZE ||
          CModelInfo::GetModelInfo(id) == nil) {
        snprintf(buf, sizeof(buf), "car class %d slot %d holds %d", c, i, id);
        return buf;
      }
    }

  for (int g = 0; g < NUMPEDGROUPS; g++)
    for (int i = 0; i < NUMMODELSPERPEDGROUP; i++) {
      int32 id = CPopulation::ms_pPedGroups[g].models[i];
      if (id != -1 && (id < 0 || id >= MODELINFOSIZE ||
                       CModelInfo::GetModelInfo(id) == nil)) {
        snprintf(buf, sizeof(buf), "ped group %d slot %d holds %d", g, i, id);
        return buf;
      }
    }

  return nil;
}

static void CheckModelTables(const char *step) {
  const char *bad = FindBadModelTableEntry();
  if (bad != nil)
    debug("mods: %s: %s\n", step, bad);
}

void CModLoader::ProcessMapReload(void) {
  if (!s_mapReloadPending && !s_dataReloadPending)
    return;

  // data first: a map object that appears with the reload already has its
  // object.dat entry
  if (s_dataReloadPending) {
    s_dataReloadPending = false;
    ReloadModData();
    CheckModelTables("after the data files");
  }

  if (!s_mapReloadPending)
    return;
  s_mapReloadPending = false;
  bool levelReload = s_levelReloadPending;
  debug("mods: pending reload, level=%d\n", (int)levelReload);
  s_levelReloadPending = false;
  CheckModelTables("before the map");
  if (levelReload) {
    // Nothing may be half way through the streamer while the definitions
    // and the collision are replaced: a request that spans a re-read model
    // is what leaves the list holding an entry that no longer maps to the
    // table. Drop the queue and let it fill again from the new state.
    CStreaming::FlushRequestList();
  }
  // The scenes are taken out of the world first and the sector lists are only
  // swept at the end of this; a pool giving pages back in between would pull
  // the memory of a just freed object out from under that sweep.
  PoolSuspendAutoTrim(true);
  CFileLoader::ReloadModScenes(levelReload);
  PoolSuspendAutoTrim(false);
  CheckModelTables("after the scenes");
  if (levelReload) {
    // a level reload brings the collision back from the files as they are
    // now; no restart, so the player, the script and the pools stay. It runs
    // after the scenes were taken out: a scene is removed with the collision
    // it was added with, so it leaves its sectors cleanly.
    CColStore::ReloadAll();
    CheckModelTables("after the collision");
  }
  // cranes keep pointers into the map; the objects they pointed at may be
  // gone now, so they are cleared instead of being left to dereference them
  CCranes::InitCranes();
  CheckModelTables("after the cranes");
  // the map took its entities out of the pools; give whole free tail chunks
  // back to the system instead of keeping them until the process ends
  CPools::TrimPools();
  CheckModelTables("after the pools");
}

int CModLoader::GetModCount(void) { return s_numMods; }

const char *CModLoader::GetModName(int index) {
  if (index < 0 || index >= s_numMods)
    return "";
  return s_mods[index].name.c_str();
}

int32 CModLoader::GetModPriority(int index) {
  if (index < 0 || index >= s_numMods)
    return 0;
  return s_mods[index].priority;
}

bool CModLoader::GetModEnabled(int index) {
  if (index < 0 || index >= s_numMods)
    return false;
  return s_mods[index].enabled != 0;
}

// The enabled mods in the order their files are applied. The script loader
// merges the manifests in this order, so the same mod that wins a file
// conflict also wins a script name.
static std::vector<std::string> s_orderNames;
static std::vector<std::string> s_orderPaths;

static void RefreshOrder(void) {
  std::vector<int32> order;
  GetApplyOrder(order);

  s_orderNames.clear();
  s_orderPaths.clear();
  for (size_t i = 0; i < order.size(); i++) {
    s_orderNames.push_back(s_mods[order[i]].name);
    s_orderPaths.push_back(s_mods[order[i]].path);
  }
}

int CModLoader::GetOrderedCount(void) {
  RefreshOrder();
  return (int)s_orderNames.size();
}

const char *CModLoader::GetOrderedName(int index) {
  RefreshOrder();
  if (index < 0 || index >= (int)s_orderNames.size())
    return nil;
  return s_orderNames[index].c_str();
}

const char *CModLoader::GetOrderedPath(int index) {
  RefreshOrder();
  if (index < 0 || index >= (int)s_orderPaths.size())
    return nil;
  return s_orderPaths[index].c_str();
}

// Which mod provides this game file, or nil when the game's own copy is the
// one that is read. A mod's require is kept inside the files it provides, and
// this is what it asks.
const char *CModLoader::GetFileOwner(const char *path) {
  if (!s_initialised || path == nil)
    return nil;

  std::string key = path;
  NormalizePath(key);

  std::unordered_map<std::string, std::string>::iterator it =
      s_fileOwners.find(key);
  if (it == s_fileOwners.end()) {
    // the same fallback Resolve uses: a request that is only a file name
    size_t slash = key.find_last_of('\\');
    if (slash == std::string::npos)
      return nil;
    it = s_fileOwnersByName.find(key.substr(slash + 1));
    if (it == s_fileOwnersByName.end())
      return nil;
  }
  return it->second.c_str();
}

bool CModLoader::Resolve(const char *path, char *out, int outSize) {
  if (!s_initialised || s_files.empty() || path == nil)
    return false;

  std::string key = path;
  NormalizePath(key);

  // the level file is merged, never replaced, and mod files themselves are
  // opened by their own path
  if (IsLevelFileName(key))
    return false;
  if (key.compare(0, sizeof(MODS_DIR), MODS_DIR "\\") == 0)
    return false;
  // an absolute path is explicit. It is also what the merged data files open,
  // so without this the game's own handling.cfg would resolve to a mod's.
  if (strchr(path, ':') != nil || path[0] == '\\')
    return false;

  std::unordered_map<std::string, std::string>::iterator it = s_files.find(key);

  if (it == s_files.end()) {
    // A script is always asked for by its full path, and falling back to
    // the file name would let a mod's scripts/main.lua answer a request for
    // scripts/system/demo/main.lua. Models do need the fallback: a loose
    // file is often asked for by whichever path the IDE gives it.
    const char *dot = strrchr(key.c_str(), '.');
    if (dot != nil && _stricmp(dot, ".lua") == 0)
      return false;

    // requests can be relative to the current directory, in which case
    // only the file name is passed
    size_t slash = key.find_last_of('\\');
    if (slash != std::string::npos)
      key = key.substr(slash + 1);
    it = s_filesByName.find(key);
    if (it == s_filesByName.end())
      return false;
  }

  if ((int)it->second.size() >= outSize)
    return false;

  strcpy(out, it->second.c_str());
  return true;
}

int CModLoader::GetLevelFileCount(void) { return (int)s_levelFiles.size(); }

// The file a mod wants parsed as the game's own copy of a data file, already
// resolved to its full path, or nil.
const char *CModLoader::GetOverrideFile(const char *relative) {
  static std::string normalised;

  if (!s_initialised || relative == nil)
    return nil;

  normalised = relative;
  for (size_t c = 0; c < normalised.size(); c++) {
    if (normalised[c] == '/')
      normalised[c] = '\\';
    normalised[c] = (char)tolower((unsigned char)normalised[c]);
  }

  std::unordered_map<std::string, std::string>::iterator it =
      s_override.find(normalised);
  if (it == s_override.end())
    return nil;
  return it->second.c_str();
}

// Every mod file that provides this game path, in apply order. Data files that
// know how to merge themselves (handling.cfg) ask for all of them instead of
// taking the winning one.
int CModLoader::GetProvidedFileCount(const char *relative) {
  if (!s_initialised)
    return 0;
  const char *replaced = GetOverrideFile(relative);
  std::vector<int32> order;
  GetApplyOrder(order);
  int count = 0;
  for (size_t i = 0; i < order.size(); i++) {
    std::string path = s_mods[order[i]].path + "\\" + relative;
    if (!FileExists(path))
      continue;
    // the file that is used as the game's own copy does not also merge
    if (replaced != nil && path == replaced)
      continue;
    count++;
  }
  return count;
}

const char *CModLoader::GetProvidedFile(const char *relative, int index) {
  static std::string found;
  if (!s_initialised || index < 0)
    return nil;

  const char *replaced = GetOverrideFile(relative);
  std::vector<int32> order;
  GetApplyOrder(order);
  for (size_t i = 0; i < order.size(); i++) {
    std::string path = s_mods[order[i]].path + "\\" + relative;
    if (!FileExists(path))
      continue;
    if (replaced != nil && path == replaced)
      continue;
    if (index-- == 0) {
      found = path;
      return found.c_str();
    }
  }
  return nil;
}

const char *CModLoader::GetLevelFile(int index) {
  if (index < 0 || index >= (int)s_levelFiles.size())
    return nil;
  return s_levelFiles[index].c_str();
}

// Every line of every readme, in apply order. A parser takes the lines it can
// parse, so one readme can carry handling, carcols, weapon and level lines at
// the same time, the way the Mod Loader plugin does it.
std::vector<std::string> CModLoader::GetReadmeLines(void) {
  std::vector<std::string> lines;

  for (size_t i = 0; i < s_readmes.size(); i++) {
    FILE *f = fopen(s_readmes[i].c_str(), "r");
    if (f == nil)
      continue;

    char buffer[1024];
    while (fgets(buffer, sizeof(buffer), f)) {
      size_t len = strcspn(buffer, "\r\n");
      if (len > 0 && len < sizeof(buffer)) {
        buffer[len] = '\0';
        lines.push_back(buffer);
      }
    }
    fclose(f);
  }

  return lines;
}

int CModLoader::GetTextFileCount(void) { return (int)s_textFiles.size(); }
const char *CModLoader::GetTextFile(int index) {
  if (index < 0 || index >= (int)s_textFiles.size())
    return nil;
  return s_textFiles[index].c_str();
}

int CModLoader::GetMusicFileCount(void) { return (int)s_musicFiles.size(); }

const char *CModLoader::GetMusicFile(int index) {
  if (index < 0 || index >= (int)s_musicFiles.size())
    return nil;
  return s_musicFiles[index].c_str();
}

// One file's data lines, without comments, blank lines or the terminator.
static void ReadDataLines(const char *path, const char *commentChars,
                          const char *stopLine,
                          std::vector<std::string> &lines) {
  FILE *file = fopen(path, "r");
  if (file == nil) {
    debug("mods: cannot read %s\n", path);
    return;
  }

  char buffer[2048];
  while (fgets(buffer, sizeof(buffer), file)) {
    std::string line = buffer;
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
      line.pop_back();
    size_t start = line.find_first_not_of(" \t");
    if (start == std::string::npos)
      continue;
    line = line.substr(start);

    if (stopLine != nil && _stricmp(line.c_str(), stopLine) == 0)
      break;
    if (strchr(commentChars, line[0]) != nil)
      continue;

    lines.push_back(line);
  }

  fclose(file);
}

// The first word of a data line, lowercased; the name these files put in front
// of the values, which is what a mod's line is matched by.
static std::string DataLineName(const std::string &line) {
  size_t end = line.find_first_of(" \t");
  std::string name = end == std::string::npos ? line : line.substr(0, end);
  for (size_t i = 0; i < name.size(); i++)
    name[i] = tolower((unsigned char)name[i]);
  return name;
}

bool CModLoader::MergeDataFile(const char *relative, const char *gamePath,
                               const char *commentChars, const char *stopLine,
                               bool nameKeyed, std::string &out) {
  std::vector<std::string> merged;
  const char *replaced = GetOverrideFile(relative);
  ReadDataLines(replaced ? replaced : gamePath, commentChars, stopLine, merged);
  if (merged.empty())
    return false;

  // the game's file defines the numbers; a line is found again by the name in
  // front of it, so a mod only has to ship the entries it changes
  std::map<std::string, size_t> byName;
  if (nameKeyed)
    for (size_t i = 0; i < merged.size(); i++)
      byName.insert(std::make_pair(DataLineName(merged[i]), i));

  int count = GetProvidedFileCount(relative);
  for (int i = 0; i < count; i++) {
    const char *path = GetProvidedFile(relative, i);
    if (path == nil)
      continue;

    std::vector<std::string> lines;
    ReadDataLines(path, commentChars, stopLine, lines);
    for (size_t n = 0; n < lines.size(); n++) {
      if (nameKeyed) {
        std::map<std::string, size_t>::iterator it =
            byName.find(DataLineName(lines[n]));
        if (it != byName.end()) {
          merged[it->second] = lines[n];
          continue;
        }
      }

      // a name the game does not have, or a file without names: a line in
      // the same place replaces, one past the end is added
      if (n < merged.size())
        merged[n] = lines[n];
      else
        merged.push_back(lines[n]);
    }
  }

  out.clear();
  for (size_t i = 0; i < merged.size(); i++) {
    out += merged[i];
    out += '\n';
  }
  return true;
}

void CModLoader::RegisterLooseFiles(void) {
  if (!s_initialised || s_files.empty())
    return;

  for (std::unordered_map<std::string, std::string>::iterator it =
           s_files.begin();
       it != s_files.end(); ++it) {
    const std::string &key = it->first;

    if (key.size() < 4)
      continue;

    // map data is loaded through the level file, not as loose streaming
    if (key.compare(0, 5, "data\\") == 0)
      continue;

    const char *ext = key.c_str() + key.size() - 4;
    if (strcmp(ext, ".dff") != 0 && strcmp(ext, ".txd") != 0 &&
        strcmp(ext, ".col") != 0 && strcmp(ext, ".ifp") != 0)
      continue;

    CStreaming::RegisterLooseFile(it->second.c_str());
  }
}

// The streaming buffers are allocated from the biggest file found in a DIR
// folder, because a loose file is read into a channel buffer in one piece. A
// mod's own loose files are read the same way, so they have to be counted too,
// or a texture larger than the buffer can never be loaded.
uint32 CModLoader::GetLargestLooseFileSectors(void) {
  uint32 biggest = 0;
  for (size_t i = 0; i < s_loosePaths.size(); i++) {
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    if (!GetFileAttributesExA(s_loosePaths[i].c_str(), GetFileExInfoStandard,
                              &attributes))
      continue;
    uint32 sectors =
        ((uint32)attributes.nFileSizeLow + CDSTREAM_SECTOR_SIZE - 1) /
        CDSTREAM_SECTOR_SIZE;
    if (sectors > biggest)
      biggest = sectors;
  }
  return biggest;
}

void CModLoader::AddImages(void) {
  std::vector<int32> order;
  GetApplyOrder(order);

  debug("mods: AddImages, %d mods in order, %d images\n", (int)order.size(),
        GetImageCount());

  for (size_t n = 0; n < order.size(); n++) {
    ModInfo &mod = s_mods[order[n]];
    for (size_t i = 0; i < mod.images.size(); i++) {
      ModImage &image = mod.images[i];
      if (CdStreamGetNumImages() >= MAX_CDIMAGES) {
        debug("mods: no cd image slot left for %s\n", image.img.c_str());
        continue;
      }
      if (!CdStreamAddImage(image.img.c_str())) {
        debug("mods: could not open %s\n", image.img.c_str());
        continue;
      }
      image.index = CdStreamGetNumImages() - 1;
      debug("mods: image %d is %s\n", image.index, image.img.c_str());
    }
  }
}

int CModLoader::GetImageCount(void) {
  int count = 0;
  for (int32 i = 0; i < s_numMods; i++)
    count += (int)s_mods[i].images.size();
  return count;
}

void CModLoader::SetModEnabled(int index, bool enabled) {
  if (index < 0 || index >= s_numMods)
    return;
  if ((s_mods[index].enabled != 0) == enabled)
    return;

  s_mods[index].baseEnabled = enabled ? 1 : 0;
  s_mods[index].enabled = s_mods[index].baseEnabled;
  debug("mods: %s switched %s\n", s_mods[index].name.c_str(),
        enabled ? "on" : "off");

  // the menu changed the set of files, so rebuild it and keep the change
  s_menuEdited = index;
  s_configDirty = true;
  Reload();
}

void CModLoader::SetModPriority(int index, int32 priority) {
  if (index < 0 || index >= s_numMods)
    return;
  if (priority < 0)
    priority = 0;
  if (priority > 100)
    priority = 100;
  if (priority == s_mods[index].priority)
    return;

  s_mods[index].basePriority = priority;
  s_mods[index].priority = priority;
  debug("mods: %s priority %d\n", s_mods[index].name.c_str(), priority);

  s_menuEdited = index;
  s_configDirty = true;
  Reload();
}

int CModLoader::GetProfileCount(void) { return (int)s_profileNames.size(); }

const char *CModLoader::GetProfileName(int index) {
  if (index < 0 || index >= (int)s_profileNames.size())
    return "";
  return s_profileNames[index].c_str();
}

int CModLoader::GetProfileIndex(void) {
  for (size_t i = 0; i < s_profileNames.size(); i++)
    if (s_profileNames[i] == s_profile)
      return (int)i;
  return 0;
}

bool CModLoader::SelectProfile(int index) {
  if (s_profileFromCommandLine)
    return false;
  if (index < 0 || index >= (int)s_profileNames.size())
    return false;
  if (s_profileNames[index] == s_profile)
    return true;

  s_profile = s_profileNames[index];
  debug("mods: profile %s selected\n", s_profile.c_str());
  s_configDirty = true;
  Reload();
  return true;
}

bool CModLoader::IsProfileLocked(void) { return s_profileFromCommandLine; }

// The Mods page needs a key for every row before the list is drawn. Only the
// rows on the page that is about to be shown matter; the title and the row
// labels stay the same.
void CModLoader::UpdateMenuText(int page) {
  static const struct {
    const char *key;
    const char *text;
  } fixed[] = {
      {"FET_MOD", "MODS"}, {"FEO_MOD", "MODS"},        {"MEN_MPF", "PROFILE"},
      {"MEN_MPG", "PAGE"}, {"MEN_MPR", "RELOAD MODS"},
  };

  wchar wide[128];
  for (size_t i = 0; i < sizeof(fixed) / sizeof(fixed[0]); i++) {
    int c = 0;
    for (; c < 127 && fixed[i].text[c] != '\0'; c++)
      wide[c] = (unsigned char)fixed[i].text[c];
    wide[c] = '\0';
    TheText.AddCustomKey(fixed[i].key, wide);
  }

  // the page size is shared with MenuScreensCustom.cpp, which draws the rows
  for (int row = 0; row < MODS_PAGE_ROWS; row++) {
    int32 mod = page * MODS_PAGE_ROWS + row;
    char key[8];
    sprintf(key, "MM%02d", row + 1);

    int c = 0;
    if (mod >= 0 && mod < s_numMods) {
      const char *name = s_mods[mod].name.c_str();
      for (; c < 127 && name[c] != '\0'; c++)
        wide[c] = (unsigned char)name[c];
    }
    wide[c] = '\0';
    TheText.AddCustomKey(key, wide);
  }
}
