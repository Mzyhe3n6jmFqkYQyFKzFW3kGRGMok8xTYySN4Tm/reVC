#include "common.h"

#include <algorithm>
#include <string>
#include <vector>

#include "FileMgr.h"
#include "LuaHooks.h"
#include "LuaVM.h"
#include "ModLoader.h"

extern bool ReadIniIfExists(const char *cat, const char *key, char *out,
                            int size);
extern void StoreIni(const char *cat, const char *key, char *val, int size);
#include "ScriptManager.h"
#include "ScriptThreads.h"

// scripts/manifest.toml, and one in every mod that brings scripts:
//
//   namespace = "mymod"     # optional: what other sources call us
//   directory = "mymod/lib" # optional: the folder that name reaches
//
//   [[script]]
//   name  = "demo"
//   path  = "sys/demo"      # a folder, or a .lua file
//   entry = "main.lua"      # the file inside the folder (default main.lua)
//   kind  = "system"        # "story" is saved with the game, "system" is not
//   order = 10              # lower runs first
//
// The game's own manifest is read from the game folder, then each enabled
// mod's from mods/<mod>/scripts/manifest.toml, in the order the mod loader
// applies files. The lists add up instead of replacing one another, so a mod
// only writes the entries it brings.
//
// A source is the game ("game") or one mod, by its folder name. Every source
// has its own module space (require) and its own environment, a sandbox over
// the shared layer the core scripts export into. `namespace` publishes a source
// and `directory` is the folder the name reaches, so a mod can keep part of its
// scripts private: without a namespace it is private altogether.
//
// The parser only understands what the manifest uses: [[table]], strings,
// integers, booleans and comments. Anything else is reported and skipped.

namespace {

struct ScriptEntry {
  std::string name;
  std::string title; // what the new game menu shows for a story
  std::string path;
  std::string entry;
  std::string kind;
  std::string source; // "game", or the mod folder the entry came from
  std::string ns;     // published namespace; empty means private
  int32 order;
  bool loaded;

  ScriptEntry()
      : entry("main.lua"), kind("system"), source("game"), order(100),
        loaded(false) {}
};

// A source that may not start a script but still publishes modules: a mod with
// a manifest and nothing to run.
struct SourceDecl {
  std::string name;
  std::string ns;
  std::string dir; // the folder the namespace reaches, "" for the root
};

std::string s_selectedStory;

std::vector<ScriptEntry> s_scripts;
std::vector<SourceDecl> s_sources;
bool s_loaded;
bool s_scanned;

// What a source is called outside its own scripts: the game's entries keep
// their name ("vice"), a mod's are prefixed ("mymod/main"). Two sources can
// both have a "main" and still be told apart, which is what a thread name, the
// story list and a reload all key on.
std::string Identity(const ScriptEntry &entry) {
  if (entry.source == "game")
    return entry.name;
  return entry.source + "/" + entry.name;
}

std::string Trim(const std::string &text) {
  size_t start = text.find_first_not_of(" \t\r\n");
  if (start == std::string::npos)
    return "";
  size_t end = text.find_last_not_of(" \t\r\n");
  return text.substr(start, end - start + 1);
}

std::string Unquote(const std::string &value) {
  if (value.size() >= 2 && (value[0] == '"' || value[0] == '\'')) {
    char quote = value[0];
    if (value[value.size() - 1] == quote)
      return value.substr(1, value.size() - 2);
  }
  return value;
}

bool IsFolder(const std::string &path) {
  return path.find('.') == std::string::npos;
}

// A published folder is a path inside scripts/: forward slashes, no leading or
// trailing one, and "." or an empty value is the root (the whole source).
std::string NormalizeDirectory(const std::string &text) {
  std::string dir = text;
  for (size_t i = 0; i < dir.size(); i++)
    if (dir[i] == '\\')
      dir[i] = '/';
  while (!dir.empty() && dir[0] == '/')
    dir.erase(0, 1);
  while (!dir.empty() && dir.back() == '/')
    dir.pop_back();
  if (dir == ".")
    dir.clear();
  return dir;
}

void LoadEntry(ScriptEntry &entry) {
  // the manifest says either where the file is, or where the folder is
  std::string file = entry.path;
  if (IsFolder(entry.path))
    file = entry.path + "/" + entry.entry;

  // an entry is a thread, not a one-off call: it may wait at the top level
  if (CScriptThreads::Start(Identity(entry).c_str(), file.c_str(), true, false,
                            entry.source.c_str())) {
    entry.loaded = true;
    debug("scripts: %s loaded from %s (%s, order %d, source %s)\n",
          Identity(entry).c_str(), file.c_str(), entry.kind.c_str(),
          entry.order, entry.source.c_str());
  } else {
    entry.loaded = false;
    debug("scripts: %s failed to load from %s\n", Identity(entry).c_str(),
          file.c_str());
  }
}

// One manifest file. `source` is who it belongs to and what its entries load
// as; the namespace and the folder it reaches come back through `declaredName`
// and `declaredDir`, so a mod that only provides modules, and has no entries to
// read them from, can still be published.
bool ParseManifest(const char *path, const char *source,
                   std::string &declaredName, std::string &declaredDir) {
  int fd = CFileMgr::OpenFile(path, "rb");
  if (fd <= 0)
    return false;

  int length = CFileMgr::GetFileLength(fd);
  char *buffer = (char *)malloc(length + 1);
  if (buffer == nil || CFileMgr::Read(fd, buffer, length) != (size_t)length) {
    free(buffer);
    CFileMgr::CloseFile(fd);
    return false;
  }
  buffer[length] = '\0';
  CFileMgr::CloseFile(fd);

  std::vector<std::string> lines;
  {
    char *cursor = buffer;
    while (cursor != nil && *cursor) {
      char *end = strchr(cursor, '\n');
      if (end != nil) {
        *end = '\0';
        lines.push_back(cursor);
        cursor = end + 1;
      } else {
        lines.push_back(cursor);
        break;
      }
    }
  }
  free(buffer);

  std::vector<ScriptEntry> entries;
  std::string ns;
  std::string dir;
  bool inEntry = false;

  for (size_t i = 0; i < lines.size(); i++) {
    std::string line = Trim(lines[i]);
    if (line.empty() || line[0] == '#')
      continue;
    if (line == "[[script]]") {
      entries.push_back(ScriptEntry());
      entries.back().source = source;
      inEntry = true;
      continue;
    }

    size_t eq = line.find('=');
    if (eq == std::string::npos) {
      debug("scripts: %s: cannot read manifest line: %s\n", path, line.c_str());
      continue;
    }
    std::string key = Trim(line.substr(0, eq));
    std::string value = Unquote(Trim(line.substr(eq + 1)));

    // namespace and directory are the file's own keys, wherever they are
    // written; a manifest that only has them publishes modules and starts
    // nothing
    if (key == "namespace") {
      ns = value;
      continue;
    }
    if (key == "directory") {
      dir = value;
      continue;
    }

    if (!inEntry) {
      debug("scripts: %s: %s is outside a [[script]] block\n", path,
            key.c_str());
      continue;
    }

    ScriptEntry &entry = entries.back();
    if (key == "name")
      entry.name = value;
    else if (key == "title")
      entry.title = value;
    else if (key == "path")
      entry.path = value;
    else if (key == "entry")
      entry.entry = value;
    else if (key == "kind")
      entry.kind = value;
    else if (key == "order")
      entry.order = atoi(value.c_str());
    else
      debug("scripts: %s: unknown manifest key %s\n", path, key.c_str());
  }

  // the namespace is the file's, so every entry it brings runs in it
  declaredName = ns;
  declaredDir = NormalizeDirectory(dir);
  for (size_t i = 0; i < entries.size(); i++) {
    entries[i].ns = ns;
    s_scripts.push_back(entries[i]);
  }

  return true;
}

// Reads the game's manifest and every mod's, and returns the entries sorted by
// the order they should start in. `loaded` survives the rescan: a reload of one
// source must not report the others' running scripts as stopped.
bool ParseAll(void) {
  std::vector<std::pair<std::string, bool>> wasLoaded;
  for (size_t i = 0; i < s_scripts.size(); i++)
    wasLoaded.push_back(
        std::make_pair(Identity(s_scripts[i]), s_scripts[i].loaded));

  s_scripts.clear();
  s_sources.clear();

  // the game's own file, by its absolute path: a mod that ships a
  // scripts/manifest.toml must not replace it, only add to it
  std::string base =
      std::string(CFileMgr::GetRootDirName()) + "scripts\\manifest.toml";
  std::string baseNs = "game";
  std::string baseDir;
  bool baseFound = ParseManifest(base.c_str(), "game", baseNs, baseDir);
  if (baseNs.empty())
    baseNs = "game";
  s_sources.push_back(SourceDecl{"game", baseNs, baseDir});
  if (!baseFound)
    debug("scripts: no scripts/manifest.toml\n");

  for (int i = 0; i < CModLoader::GetOrderedCount(); i++) {
    const char *mod = CModLoader::GetOrderedName(i);
    const char *path = CModLoader::GetOrderedPath(i);
    std::string pathFile = std::string(path) + "\\scripts\\manifest.toml";
    std::string ns, dir;
    if (ParseManifest(pathFile.c_str(), mod, ns, dir))
      s_sources.push_back(SourceDecl{mod, ns, dir});
  }

  // lowest order first, then the source and the name, so the load order is
  // stable and the game's own entries come before a mod's at equal order
  std::stable_sort(s_scripts.begin(), s_scripts.end(),
                   [](const ScriptEntry &a, const ScriptEntry &b) {
                     if (a.order != b.order)
                       return a.order < b.order;
                     if (a.source != b.source)
                       return a.source < b.source;
                     return a.name < b.name;
                   });

  for (size_t i = 0; i < s_scripts.size(); i++) {
    for (size_t n = 0; n < wasLoaded.size(); n++) {
      if (wasLoaded[n].first == Identity(s_scripts[i])) {
        s_scripts[i].loaded = wasLoaded[n].second;
        break;
      }
    }
  }

  // every source the module system can see, whether it starts a script or
  // only publishes modules
  for (size_t i = 0; i < s_sources.size(); i++)
    CLuaVM::AddSource(s_sources[i].name.c_str(), s_sources[i].ns.c_str(),
                      s_sources[i].dir.c_str());

  return !s_scripts.empty();
}

} // namespace

// What the settings say, else the first story in the manifest.
static const char *PickStory(void) {
  static std::string picked;

  if (!s_selectedStory.empty())
    return s_selectedStory.c_str();
  for (size_t i = 0; i < s_scripts.size(); i++)
    if (s_scripts[i].kind == "story") {
      picked = Identity(s_scripts[i]);
      return picked.c_str();
    }
  return nil;
}

// A story by its identity ("vice", "mymod/main"), or by its bare name when
// that name is not taken by two sources. The game's own story wins a bare name
// it shares with a mod, so an old "vice" in the settings keeps working.
static ScriptEntry *FindStory(const char *name) {
  if (name == nil || name[0] == '\0')
    return nil;

  ScriptEntry *bare = nil;
  int32 matches = 0;
  for (size_t i = 0; i < s_scripts.size(); i++) {
    if (s_scripts[i].kind != "story")
      continue;
    if (Identity(s_scripts[i]) == name)
      return &s_scripts[i];
    if (s_scripts[i].name == name) {
      bare = &s_scripts[i];
      matches++;
    }
  }
  return matches == 1 ? bare : nil;
}

void CScriptManager::Scan(void) {
  if (s_scanned)
    return;
  s_scanned = true;

  if (!ParseAll())
    return;

  char selected[64];
  if (ReadIniIfExists("Scripts", "Story", selected, sizeof(selected)))
    s_selectedStory = selected;
}

void CScriptManager::Load(void) {
  Scan();

  if (s_loaded)
    return;
  if (!CLuaVM::Init()) {
    debug("scripts: no Lua state\n");
    return;
  }

  debug("scripts: %d entries, %d sources\n", (int32)s_scripts.size(),
        (int32)s_sources.size());
  for (size_t i = 0; i < s_scripts.size(); i++) {
    // a story starts with the game, not with the state: starting it here
    // would run it before there is a world to act on
    if (s_scripts[i].kind == "story") {
      s_scripts[i].loaded = false;
      continue;
    }
    LoadEntry(s_scripts[i]);
  }
  s_loaded = true;

  // the state and the system entries are up, the world is not
  EmitHook("boot");
}

void CScriptManager::BeginGame(void) {
  Load();

  // A new game starts the campaign from its first state. A saved game will
  // put the story back where it was instead, once the save holds it; until
  // then a load restarts it, which is at least a consistent world.
  //
  // The event comes first, so a system script that waits for "init" has its
  // world set up before the story itself starts.
  EmitHook("init");

  // one campaign at a time: the threads the last one started go away, while
  // the system scripts stay up
  CScriptThreads::StopStarted();

  const char *story = SelectedStory();
  if (story[0] != '\0')
    StartStory(story);
}

int32 CScriptManager::StoryCount(void) {
  int32 count = 0;
  for (size_t i = 0; i < s_scripts.size(); i++)
    if (s_scripts[i].kind == "story")
      count++;
  return count;
}

static ScriptEntry *StoryAt(int32 index) {
  int32 seen = 0;
  for (size_t i = 0; i < s_scripts.size(); i++) {
    if (s_scripts[i].kind != "story")
      continue;
    if (seen++ == index)
      return &s_scripts[i];
  }
  return nil;
}

const char *CScriptManager::StoryNameAt(int32 index) {
  static std::string name;
  ScriptEntry *entry = StoryAt(index);
  if (entry == nil)
    return nil;
  name = Identity(*entry);
  return name.c_str();
}

const char *CScriptManager::StoryTitleAt(int32 index) {
  ScriptEntry *entry = StoryAt(index);
  if (entry == nil)
    return nil;
  return entry->title.empty() ? entry->name.c_str() : entry->title.c_str();
}

const char *CScriptManager::SelectedStory(void) {
  const char *story = PickStory();
  return story ? story : "";
}

bool CScriptManager::SelectStory(const char *name) {
  if (name == nil || name[0] == '\0')
    return false;

  Scan();

  ScriptEntry *wanted = FindStory(name);
  if (wanted == nil)
    return false;

  s_selectedStory = Identity(*wanted);
  StoreIni("Scripts", "Story", (char *)s_selectedStory.c_str(),
           (int)s_selectedStory.size() + 1);
  debug("scripts: story %s selected\n", s_selectedStory.c_str());
  return true;
}

bool CScriptManager::StartStory(const char *name) {
  if (!SelectStory(name))
    return false;

  ScriptEntry *wanted = FindStory(s_selectedStory.c_str());

  if (!CLuaVM::Init())
    return false;

  // stop every story thread; only one campaign may run
  for (size_t i = 0; i < s_scripts.size(); i++)
    if (s_scripts[i].kind == "story") {
      CScriptThreads::Stop(Identity(s_scripts[i]).c_str());
      s_scripts[i].loaded = false;
    }

  if (wanted == nil)
    return false;
  LoadEntry(*wanted);
  if (wanted->loaded)
    EmitHook("storyStart");
  return wanted->loaded;
}

void CScriptManager::Unload(void) {
  // A Lua state cannot drop what a script left behind other than by being
  // recreated, which is what a reload does. The entries stay listed so a
  // reload knows what to run again.
  for (size_t i = 0; i < s_scripts.size(); i++)
    s_scripts[i].loaded = false;
  CScriptThreads::StopAll();
  CLuaVM::Shutdown();
  s_loaded = false;
  // the manifest is read again on the next scan, so a changed one is seen
  s_scanned = false;
}

bool CScriptManager::ReloadSource(const char *source) {
  if (source == nil || source[0] == '\0')
    return false;
  // the game's own scripts are the state itself: they are ReloadAll
  if (strcmp(source, "game") == 0)
    return false;

  Scan();

  // what this source was running, so a story it had up comes back
  bool storyWasUp = false;
  for (size_t i = 0; i < s_scripts.size(); i++)
    if (s_scripts[i].source == source && s_scripts[i].kind == "story" &&
        s_scripts[i].loaded && Identity(s_scripts[i]) == s_selectedStory)
      storyWasUp = true;

  // its threads and hooks first: a hook would otherwise start a thread of a
  // source whose environment is gone
  CScriptThreads::StopSource(source);
  ClearSourceHooks(source);
  CLuaVM::DropSource(source);

  // the mod's files may have changed with the manifest
  s_scanned = false;
  Scan();

  // a name that is neither a declared source nor one of its entries is not
  // a source this build knows
  bool known = false;
  for (size_t i = 0; i < s_sources.size(); i++)
    if (s_sources[i].name == source)
      known = true;
  if (!known) {
    debug("scripts: no source called %s\n", source);
    return false;
  }

  bool restarted = false;
  for (size_t i = 0; i < s_scripts.size(); i++) {
    ScriptEntry &entry = s_scripts[i];
    if (entry.source != source)
      continue;
    entry.loaded = false;
    if (entry.kind == "story")
      continue;
    LoadEntry(entry);
    restarted = true;
  }

  if (storyWasUp)
    StartStory(s_selectedStory.c_str());

  debug("scripts: source %s reloaded (%d entries%s)\n", source,
        (int32)s_scripts.size(), restarted ? "" : ", modules only");
  return true;
}

bool CScriptManager::Reload(const char *name) {
  if (name == nil)
    return false;
  Scan();
  for (size_t i = 0; i < s_scripts.size(); i++) {
    if (Identity(s_scripts[i]) == name) {
      // the list is read again here, so the entry is looked up by
      // position after the reload rather than by the old reference
      Unload();
      Load();
      return i < s_scripts.size() && s_scripts[i].loaded;
    }
  }
  return false;
}

void CScriptManager::ReloadAll(void) {
  Unload();
  Load();
}

void CScriptManager::Recover(void) {
  // Nothing may be called on the state a panic came out of, not even the
  // scheduler's stop: the thread and hook lists are Lua's, so they go with it.
  // Shutdown first, then the scripts start again from the files.
  CLuaVM::Shutdown();
  s_loaded = false;
  for (size_t i = 0; i < s_scripts.size(); i++)
    s_scripts[i].loaded = false;
  Load();
}

int32 CScriptManager::Count(void) { return (int32)s_scripts.size(); }

const char *CScriptManager::NameAt(int32 index) {
  static std::string name;
  if (index < 0 || index >= (int32)s_scripts.size())
    return nil;
  name = Identity(s_scripts[index]);
  return name.c_str();
}

const char *CScriptManager::PathAt(int32 index) {
  if (index < 0 || index >= (int32)s_scripts.size())
    return nil;
  return s_scripts[index].path.c_str();
}

const char *CScriptManager::KindAt(int32 index) {
  if (index < 0 || index >= (int32)s_scripts.size())
    return nil;
  return s_scripts[index].kind.c_str();
}

const char *CScriptManager::SourceAt(int32 index) {
  if (index < 0 || index >= (int32)s_scripts.size())
    return nil;
  return s_scripts[index].source.c_str();
}

const char *CScriptManager::NamespaceAt(int32 index) {
  if (index < 0 || index >= (int32)s_scripts.size())
    return nil;
  return s_scripts[index].ns.c_str();
}

int32 CScriptManager::SourceCount(void) { return (int32)s_sources.size(); }

const char *CScriptManager::SourceNameAt(int32 index) {
  if (index < 0 || index >= (int32)s_sources.size())
    return nil;
  return s_sources[index].name.c_str();
}

const char *CScriptManager::SourceNamespaceAt(int32 index) {
  if (index < 0 || index >= (int32)s_sources.size())
    return nil;
  return s_sources[index].ns.c_str();
}

const char *CScriptManager::SourceDirectoryAt(int32 index) {
  if (index < 0 || index >= (int32)s_sources.size())
    return nil;
  return s_sources[index].dir.c_str();
}

void CScriptManager::Dump(void) {
  debug("scripts: %d entries, %d sources, %d loaded\n", (int32)s_scripts.size(),
        (int32)s_sources.size(),
        (int32)std::count_if(s_scripts.begin(), s_scripts.end(),
                             [](const ScriptEntry &e) { return e.loaded; }));
  for (size_t i = 0; i < s_scripts.size(); i++) {
    debug("scripts:   %-24s %-32s %-8s order %d source %-10s ns %s %s\n",
          Identity(s_scripts[i]).c_str(), s_scripts[i].path.c_str(),
          s_scripts[i].kind.c_str(), s_scripts[i].order,
          s_scripts[i].source.c_str(),
          s_scripts[i].ns.empty() ? "-" : s_scripts[i].ns.c_str(),
          s_scripts[i].loaded            ? ""
          : s_scripts[i].kind == "story" ? "(not the selected story)"
                                         : "(not loaded)");
  }
}
