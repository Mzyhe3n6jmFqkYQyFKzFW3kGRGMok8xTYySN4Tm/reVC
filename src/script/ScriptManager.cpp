#include "common.h"

#include <algorithm>
#include <string>
#include <vector>

#include "FileMgr.h"
#include "LuaVM.h"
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
	std::string path;
	std::string entry;
	std::string kind;
	int32 order;
	bool loaded;

	ScriptEntry() : entry("main.lua"), kind("system"), order(100), loaded(false) {}
};

std::vector<ScriptEntry> s_scripts;
bool s_loaded;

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

void
CScriptManager::Load(void)
{
	if(s_loaded)
		return;
	if(!CLuaVM::Init()){
		debug("scripts: no Lua state\n");
		return;
	}
	if(!ParseManifest()){
		s_loaded = true;
		return;
	}

	debug("scripts: %d entries\n", (int32)s_scripts.size());
	for(size_t i = 0; i < s_scripts.size(); i++)
		LoadEntry(s_scripts[i]);
	s_loaded = true;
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
}

bool
CScriptManager::Reload(const char *name)
{
	if(name == nil)
		return false;
	for(size_t i = 0; i < s_scripts.size(); i++){
		if(s_scripts[i].name == name){
			Unload();
			Load();
			return s_scripts[i].loaded;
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
		      s_scripts[i].loaded ? "" : "(not loaded)");
}
