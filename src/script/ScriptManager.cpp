#include "common.h"

#include <algorithm>
#include <string>
#include <vector>

#include "FileMgr.h"
#include "LuaVM.h"
#include "LuaHooks.h"

extern bool ReadIniIfExists(const char *cat, const char *key, char *out, int size);
extern void StoreIni(const char *cat, const char *key, char *val, int size);
#include "ScriptManager.h"
#include "ScriptThreads.h"

// scripts/manifest.toml
//
//   [[script]]
//   name  = "demo"
//   path  = "sys/demo"      # a folder, or a .lua file
//   entry = "main.lua"      # the file inside the folder (default main.lua)
//   kind  = "system"        # "story" is saved with the game, "system" is not
//   order = 10              # lower runs first
//
// The parser only understands what the manifest uses: [[table]], strings,
// integers, booleans and comments. Anything else is reported and skipped.

namespace {

struct ScriptEntry
{
	std::string name;
	std::string title;	// what the new game menu shows for a story
	std::string path;
	std::string entry;
	std::string kind;
	int32 order;
	bool loaded;

	ScriptEntry() : entry("main.lua"), kind("system"), order(100), loaded(false) {}
};

std::string s_selectedStory;

std::vector<ScriptEntry> s_scripts;
bool s_loaded;
bool s_scanned;
bool s_scm = false;	// the ini may ask for the SCM runtime while both exist

std::string
Trim(const std::string &text)
{
	size_t start = text.find_first_not_of(" \t\r\n");
	if(start == std::string::npos)
		return "";
	size_t end = text.find_last_not_of(" \t\r\n");
	return text.substr(start, end - start + 1);
}

std::string
Unquote(const std::string &value)
{
	if(value.size() >= 2 && (value[0] == '"' || value[0] == '\'')){
		char quote = value[0];
		if(value[value.size() - 1] == quote)
			return value.substr(1, value.size() - 2);
	}
	return value;
}

bool
IsFolder(const std::string &path)
{
	return path.find('.') == std::string::npos;
}

void
LoadEntry(ScriptEntry &entry)
{
	// the manifest says either where the file is, or where the folder is
	std::string file = entry.path;
	if(IsFolder(entry.path))
		file = entry.path + "/" + entry.entry;

	// an entry is a thread, not a one-off call: it may wait at the top level
	if(CScriptThreads::Start(entry.name.c_str(), file.c_str())){
		entry.loaded = true;
		debug("scripts: %s loaded from %s (%s, order %d)\n",
		      entry.name.c_str(), file.c_str(), entry.kind.c_str(), entry.order);
	}else{
		entry.loaded = false;
		debug("scripts: %s failed to load from %s\n", entry.name.c_str(), file.c_str());
	}
}

bool
ParseManifest(void)
{
	s_scripts.clear();

	int fd = CFileMgr::OpenFile("scripts/manifest.toml", "rb");
	if(fd <= 0){
		debug("scripts: no scripts/manifest.toml\n");
		return false;
	}
	int length = CFileMgr::GetFileLength(fd);
	char *buffer = (char*)malloc(length + 1);
	if(buffer == nil || CFileMgr::Read(fd, buffer, length) != (size_t)length){
		free(buffer);
		CFileMgr::CloseFile(fd);
		return false;
	}
	buffer[length] = '\0';
	CFileMgr::CloseFile(fd);

	std::vector<std::string> lines;
	{
		char *cursor = buffer;
		while(cursor != nil && *cursor){
			char *end = strchr(cursor, '\n');
			if(end != nil){
				*end = '\0';
				lines.push_back(cursor);
				cursor = end + 1;
			}else{
				lines.push_back(cursor);
				break;
			}
		}
	}
	free(buffer);

	for(size_t i = 0; i < lines.size(); i++){
		std::string line = Trim(lines[i]);
		if(line.empty() || line[0] == '#')
			continue;
		if(line == "[[script]]"){
			s_scripts.push_back(ScriptEntry());
			continue;
		}
		if(s_scripts.empty()){
			debug("scripts: manifest line before [[script]]: %s\n", line.c_str());
			continue;
		}

		size_t eq = line.find('=');
		if(eq == std::string::npos){
			debug("scripts: cannot read manifest line: %s\n", line.c_str());
			continue;
		}
		std::string key = Trim(line.substr(0, eq));
		std::string value = Unquote(Trim(line.substr(eq + 1)));
		ScriptEntry &entry = s_scripts.back();

		if(key == "name") entry.name = value;
		else if(key == "title") entry.title = value;
		else if(key == "path") entry.path = value;
		else if(key == "entry") entry.entry = value;
		else if(key == "kind") entry.kind = value;
		else if(key == "order") entry.order = atoi(value.c_str());
		else debug("scripts: unknown manifest key %s\n", key.c_str());
	}

	// lowest order first, name breaks a tie so the load order is stable
	std::stable_sort(s_scripts.begin(), s_scripts.end(),
		[](const ScriptEntry &a, const ScriptEntry &b){
			if(a.order != b.order) return a.order < b.order;
			return a.name < b.name;
		});

	return !s_scripts.empty();
}

}	// namespace

// What the settings say, else the first story in the manifest.
static const char *
PickStory(void)
{
	if(!s_selectedStory.empty())
		return s_selectedStory.c_str();
	for(size_t i = 0; i < s_scripts.size(); i++)
		if(s_scripts[i].kind == "story")
			return s_scripts[i].name.c_str();
	return nil;
}

void
CScriptManager::Scan(void)
{
	if(s_scanned)
		return;
	s_scanned = true;

	if(!ParseManifest())
		return;

	char selected[64];
	if(ReadIniIfExists("Scripts", "Story", selected, sizeof(selected)))
		s_selectedStory = selected;

	// The Lua scripts run the game; the SCM runtime stays off unless the ini
	// asks for it (Scripts/Scm=1), which is only useful while comparing the two.
	char scm[8];
	s_scm = ReadIniIfExists("Scripts", "Scm", scm, sizeof(scm)) && atoi(scm) != 0;
}

bool
CScriptManager::ScmEnabled(void)
{
	Scan();
	return s_scm;
}

void
CScriptManager::Load(void)
{
	Scan();

	if(s_loaded)
		return;
	if(!CLuaVM::Init()){
		debug("scripts: no Lua state\n");
		return;
	}

	debug("scripts: %d entries\n", (int32)s_scripts.size());
	for(size_t i = 0; i < s_scripts.size(); i++){
		// a story starts with the game, not with the state: starting it here
		// would run it before there is a world to act on
		if(s_scripts[i].kind == "story"){
			s_scripts[i].loaded = false;
			continue;
		}
		LoadEntry(s_scripts[i]);
	}
	s_loaded = true;

	// the state and the system entries are up, the world is not
	EmitHook("boot");
}

void
CScriptManager::BeginGame(void)
{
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
	if(story[0] != '\0')
		StartStory(story);
}

int32
CScriptManager::StoryCount(void)
{
	int32 count = 0;
	for(size_t i = 0; i < s_scripts.size(); i++)
		if(s_scripts[i].kind == "story")
			count++;
	return count;
}

static ScriptEntry *
StoryAt(int32 index)
{
	int32 seen = 0;
	for(size_t i = 0; i < s_scripts.size(); i++){
		if(s_scripts[i].kind != "story")
			continue;
		if(seen++ == index)
			return &s_scripts[i];
	}
	return nil;
}

const char *
CScriptManager::StoryNameAt(int32 index)
{
	ScriptEntry *entry = StoryAt(index);
	return entry ? entry->name.c_str() : nil;
}

const char *
CScriptManager::StoryTitleAt(int32 index)
{
	ScriptEntry *entry = StoryAt(index);
	if(entry == nil)
		return nil;
	return entry->title.empty() ? entry->name.c_str() : entry->title.c_str();
}

const char *
CScriptManager::SelectedStory(void)
{
	const char *story = PickStory();
	return story ? story : "";
}

bool
CScriptManager::SelectStory(const char *name)
{
	if(name == nil || name[0] == '\0')
		return false;

	Scan();

	ScriptEntry *wanted = nil;
	for(size_t i = 0; i < s_scripts.size(); i++)
		if(s_scripts[i].kind == "story" && s_scripts[i].name == name)
			wanted = &s_scripts[i];
	if(wanted == nil)
		return false;

	s_selectedStory = name;
	StoreIni("Scripts", "Story", (char*)name, (int)strlen(name) + 1);
	debug("scripts: story %s selected\n", name);
	return true;
}

bool
CScriptManager::StartStory(const char *name)
{
	if(!SelectStory(name))
		return false;

	ScriptEntry *wanted = nil;
	for(size_t i = 0; i < s_scripts.size(); i++)
		if(s_scripts[i].kind == "story" && s_scripts[i].name == name)
			wanted = &s_scripts[i];

	if(!CLuaVM::Init())
		return false;

	// stop every story thread; only one campaign may run
	for(size_t i = 0; i < s_scripts.size(); i++)
		if(s_scripts[i].kind == "story"){
			CScriptThreads::Stop(s_scripts[i].name.c_str());
			s_scripts[i].loaded = false;
		}

	LoadEntry(*wanted);
	return wanted->loaded;
}

void
CScriptManager::Unload(void)
{
	// A Lua state cannot drop what a script left behind other than by being
	// recreated, which is what a reload does. The entries stay listed so a
	// reload knows what to run again.
	for(size_t i = 0; i < s_scripts.size(); i++)
		s_scripts[i].loaded = false;
	CScriptThreads::StopAll();
	CLuaVM::Shutdown();
	s_loaded = false;
	// the manifest is read again on the next scan, so a changed one is seen
	s_scanned = false;
}

bool
CScriptManager::Reload(const char *name)
{
	if(name == nil)
		return false;
	for(size_t i = 0; i < s_scripts.size(); i++){
		if(s_scripts[i].name == name){
			// the list is read again here, so the entry is looked up by
			// position after the reload rather than by the old reference
			Unload();
			Load();
			return i < s_scripts.size() && s_scripts[i].loaded;
		}
	}
	return false;
}

void
CScriptManager::ReloadAll(void)
{
	Unload();
	Load();
}

int32
CScriptManager::Count(void)
{
	return (int32)s_scripts.size();
}

const char *
CScriptManager::NameAt(int32 index)
{
	if(index < 0 || index >= (int32)s_scripts.size())
		return nil;
	return s_scripts[index].name.c_str();
}

const char *
CScriptManager::PathAt(int32 index)
{
	if(index < 0 || index >= (int32)s_scripts.size())
		return nil;
	return s_scripts[index].path.c_str();
}

const char *
CScriptManager::KindAt(int32 index)
{
	if(index < 0 || index >= (int32)s_scripts.size())
		return nil;
	return s_scripts[index].kind.c_str();
}

void
CScriptManager::Dump(void)
{
	debug("scripts: %d entries, %d loaded\n", (int32)s_scripts.size(),
	      (int32)std::count_if(s_scripts.begin(), s_scripts.end(),
	                           [](const ScriptEntry &e){ return e.loaded; }));
	for(size_t i = 0; i < s_scripts.size(); i++)
		debug("scripts:   %-16s %-32s %-8s order %d %s\n",
		      s_scripts[i].name.c_str(), s_scripts[i].path.c_str(),
		      s_scripts[i].kind.c_str(), s_scripts[i].order,
		      s_scripts[i].loaded ? "" :
		      s_scripts[i].kind == "story" ? "(not the selected story)" : "(not loaded)");
}
