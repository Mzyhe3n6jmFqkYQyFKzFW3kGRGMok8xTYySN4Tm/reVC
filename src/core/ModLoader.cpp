#ifdef _WIN32
#include <windows.h>
#endif

#include "common.h"
#include "ModLoader.h"
#include "Streaming.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>

#define MODLOADER_DIR    "modloader"
#define MAX_MODS         32
#define MAX_SCAN_DEPTH   4

struct ModInfo
{
	std::string name;
	std::string dir;
};

static ModInfo s_mods[MAX_MODS];
static int32 s_numMods;
static bool s_initialised;
static std::string s_root;

// lowercased path relative to the mod folder -> full path
static std::unordered_map<std::string, std::string> s_files;
// lowercased file name -> full path, for requests without a directory
static std::unordered_map<std::string, std::string> s_filesByName;
static std::vector<std::string> s_levelFiles;

static void
NormalizePath(std::string &path)
{
	for(size_t i = 0; i < path.size(); i++){
		if(path[i] == '/')
			path[i] = '\\';
		path[i] = tolower(path[i]);
	}
	while(!path.empty() && (path[0] == '\\' || path[0] == ' ' || path[0] == '\t'))
		path.erase(0, 1);
	while(!path.empty() && (path.back() == ' ' || path.back() == '\t' || path.back() == '\r' || path.back() == '\n'))
		path.pop_back();
}

static void
ScanDirectory(const ModInfo &mod, const std::string &relative, int depth)
{
	WIN32_FIND_DATAA found;
	std::string pattern = mod.dir + "\\" + (relative.empty() ? "*.*" : relative + "\\*.*");
	HANDLE h = FindFirstFileA(pattern.c_str(), &found);
	if(h == INVALID_HANDLE_VALUE)
		return;

	do {
		if(strcmp(found.cFileName, ".") == 0 || strcmp(found.cFileName, "..") == 0)
			continue;

		std::string child = relative.empty() ? found.cFileName : relative + "\\" + found.cFileName;

		if(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY){
			if(depth < MAX_SCAN_DEPTH)
				ScanDirectory(mod, child, depth + 1);
			continue;
		}

		std::string key = child;
		NormalizePath(key);

		// later mods win, so simply overwrite
		s_files[key] = s_root + mod.dir + "\\" + child;

		size_t slash = key.find_last_of('\\');
		std::string name = slash == std::string::npos ? key : key.substr(slash + 1);
		s_filesByName[name] = s_root + mod.dir + "\\" + child;
	} while(FindNextFileA(h, &found));

	FindClose(h);
}

void
CModLoader::Initialise(void)
{
	if(s_initialised)
		return;
	s_initialised = true;

	// the game changes the working directory, so mod paths are kept absolute
	char cwd[260];
	if(GetCurrentDirectoryA(sizeof(cwd), cwd) != 0)
		s_root = std::string(cwd) + "\\";

	WIN32_FIND_DATAA found;
	HANDLE h = FindFirstFileA(MODLOADER_DIR "\\*", &found);
	if(h == INVALID_HANDLE_VALUE)
		return;

	do {
		if(!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
			continue;
		if(strcmp(found.cFileName, ".") == 0 || strcmp(found.cFileName, "..") == 0)
			continue;
		if(s_numMods >= MAX_MODS){
			debug("modloader: too many mods, %s ignored\n", found.cFileName);
			continue;
		}
		ModInfo &mod = s_mods[s_numMods++];
		mod.name = found.cFileName;
		mod.dir = MODLOADER_DIR "\\" + mod.name;
	} while(FindNextFileA(h, &found));

	FindClose(h);

	// folder name order, so the later folder wins a conflict
	std::sort(s_mods, s_mods + s_numMods, [](const ModInfo &a, const ModInfo &b){ return a.name < b.name; });

	for(int32 i = 0; i < s_numMods; i++){
		ScanDirectory(s_mods[i], "", 0);

		std::string levelFile = s_root + s_mods[i].dir + "\\data\\gta_vc.dat";
		if(GetFileAttributesA(levelFile.c_str()) != INVALID_FILE_ATTRIBUTES)
			s_levelFiles.push_back(levelFile);
	}

	debug("modloader: %d mods, %d files, %d level files\n",
		s_numMods, (int)s_files.size(), (int)s_levelFiles.size());
	debug("modloader: privateisle.ide indexed: %d\n",
		(int)(s_files.count("data\\maps\\privateisle\\privateisle.ide") != 0));
}

int
CModLoader::GetModCount(void)
{
	return s_numMods;
}

static bool
IsLevelFile(const std::string &key)
{
	return key == "data\\gta_vc.dat";
}

bool
CModLoader::Resolve(const char *path, char *out, int outSize)
{
	if(!s_initialised || s_numMods == 0 || path == nil)
		return false;

	std::string key = path;
	NormalizePath(key);

	// the level file is merged, never replaced, and mod files themselves are
	// opened by their own path
	if(IsLevelFile(key))
		return false;
	if(key.compare(0, sizeof(MODLOADER_DIR), MODLOADER_DIR "\\") == 0)
		return false;

	std::unordered_map<std::string, std::string>::iterator it = s_files.find(key);

	if(it == s_files.end()){
		// requests can be relative to the current directory, in which case
		// only the file name is passed
		size_t slash = key.find_last_of('\\');
		if(slash != std::string::npos)
			key = key.substr(slash + 1);
		it = s_filesByName.find(key);
		if(it == s_files.end())
			return false;
	}

	if((int)it->second.size() >= outSize)
		return false;

	strcpy(out, it->second.c_str());
	return true;
}

int
CModLoader::GetLevelFileCount(void)
{
	return (int)s_levelFiles.size();
}

const char *
CModLoader::GetLevelFile(int index)
{
	if(index < 0 || index >= (int)s_levelFiles.size())
		return nil;
	return s_levelFiles[index].c_str();
}

void
CModLoader::RegisterLooseFiles(void)
{
	if(!s_initialised || s_files.empty())
		return;

	for(std::unordered_map<std::string, std::string>::iterator it = s_files.begin(); it != s_files.end(); ++it){
		const std::string &key = it->first;

		if(key.size() < 4)
			continue;

		// map data is loaded through the level file, not as loose streaming
		if(key.compare(0, 5, "data\\") == 0)
			continue;

		const char *ext = key.c_str() + key.size() - 4;
		if(strcmp(ext, ".dff") != 0 && strcmp(ext, ".txd") != 0 &&
		   strcmp(ext, ".col") != 0 && strcmp(ext, ".ifp") != 0)
			continue;

		CStreaming::RegisterLooseFile(it->second.c_str());
	}
}
