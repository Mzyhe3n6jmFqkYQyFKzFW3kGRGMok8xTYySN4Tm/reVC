#include "common.h"
#include "crossplatform.h"
#include "FileMgr.h"

#include <string>

#ifdef __APPLE__
#include <errno.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

static bool
CreateDirectoryTree(const char *path)
{
	char current[PATH_MAX];
	int length = snprintf(current, sizeof(current), "%s", path);
	if(length < 0 || length >= (int)sizeof(current))
		return false;

	for(char *separator = current + 1; *separator != '\0'; separator++){
		if(*separator != '/')
			continue;

		*separator = '\0';
		if(mkdir(current, 0755) != 0 && errno != EEXIST){
			*separator = '/';
			return false;
		}
		*separator = '/';
	}

	return mkdir(current, 0755) == 0 || errno == EEXIST;
}

const char *
GetMacOSUserFilesFolder()
{
	static char path[PATH_MAX];
	const char *home = getenv("HOME");
	if(home == nil || home[0] == '\0'){
		struct passwd *user = getpwuid(getuid());
		home = user == nil ? nil : user->pw_dir;
	}
	if(home == nil || home[0] == '\0')
		return "userfiles";

	const char *relativePath = "Library/Application Support/reVC";
	int length = snprintf(path, sizeof(path), "%s/%s", home, relativePath);
	if(length < 0 || length >= (int)sizeof(path))
		return "userfiles";

	if(!CreateDirectoryTree(path))
		debug("Couldn't create macOS user files directory: %s\n", path);
	return path;
}
#endif

// Codes compatible with Windows and Linux
#ifndef _WIN32

// For internal use
// wMilliseconds is not needed
void tmToSystemTime(const tm *tm, SYSTEMTIME *out) {
    out->wYear = tm->tm_year + 1900;
    out->wMonth = tm->tm_mon + 1;
    out->wDayOfWeek = tm->tm_wday;
    out->wDay = tm->tm_mday;
    out->wHour = tm->tm_hour;
    out->wMinute = tm->tm_min;
    out->wSecond = tm->tm_sec;
}

void GetLocalTime_CP(SYSTEMTIME *out) {
    time_t timestamp = time(nil);
    tm *localTm = localtime(&timestamp);
    tmToSystemTime(localTm, out);
}
#endif

// Compatible with Linux/POSIX and MinGW on Windows
#ifndef _WIN32
HANDLE FindFirstFile(const char* pathname, WIN32_FIND_DATA* firstfile) {
	char pathCopy[MAX_PATH];
	strcpy(pathCopy, pathname);

	char *folder = strtok(pathCopy, "*");
	char *extension = strtok(NULL, "*");

    // because I remember like strtok might not return NULL for last delimiter
    if (extension && extension - folder == strlen(pathname))
        extension = nil;
	
	// Case-sensitivity and backslashes...
    // Will be freed at the bottom
    char *realFolder = casepath(folder);
	if (realFolder) {
        folder = realFolder;
	}

	strncpy(firstfile->folder, folder, sizeof(firstfile->folder));

	if (extension)
		strncpy(firstfile->extension, extension, sizeof(firstfile->extension));
	else
		firstfile->extension[0] = '\0';

    if (realFolder)
        free(realFolder);

	HANDLE d;
	if ((d = (HANDLE)opendir(firstfile->folder)) == NULL || !FindNextFile(d, firstfile))
		return NULL;

	return d;
}

bool FindNextFile(HANDLE d, WIN32_FIND_DATA* finddata) {
	dirent *file;
	static struct stat fileStats;
	static char path[PATH_MAX], relativepath[NAME_MAX + sizeof(finddata->folder) + 1];
	int extensionLen = strlen(finddata->extension);
	while ((file = readdir((DIR*)d)) != NULL) {

		// We only want "DT_REG"ular Files, but reportedly some FS and OSes gives DT_UNKNOWN as type.
		if ((file->d_type == DT_UNKNOWN || file->d_type == DT_REG || file->d_type == DT_LNK) &&
			(extensionLen == 0 || strncasecmp(&file->d_name[strlen(file->d_name) - extensionLen], finddata->extension, extensionLen) == 0)) {

			sprintf(relativepath, "%s/%s", finddata->folder, file->d_name);
			realpath(relativepath, path);
			stat(path, &fileStats);
			strncpy(finddata->cFileName, file->d_name, sizeof(finddata->cFileName));
			finddata->ftLastWriteTime = fileStats.st_mtime;
			return true;
		}
	}
	return false;
}

void GetDateFormat(int unused1, int unused2, SYSTEMTIME* in, int unused3, char* out, int size) {
	tm linuxTime;
	linuxTime.tm_year = in->wYear - 1900;
	linuxTime.tm_mon = in->wMonth - 1;
	linuxTime.tm_wday = in->wDayOfWeek;
	linuxTime.tm_mday = in->wDay;
	linuxTime.tm_hour = in->wHour;
	linuxTime.tm_min = in->wMinute;
	linuxTime.tm_sec = in->wSecond;
#if defined ANDROID
	strftime(out, size, "%Y-%m-%d", &linuxTime);
#else
    strftime(out, size,  nl_langinfo(D_FMT), &linuxTime);
#endif
}

void FileTimeToSystemTime(time_t* writeTime, SYSTEMTIME* out) {
	tm *ptm = gmtime(writeTime);
	tmToSystemTime(ptm, out);
}
#endif

// ---------------------------------------------------------------------------
// Files and directories, see the declarations in crossplatform.h.
//
// Windows keeps the Win32 calls the callers used before, so the same mods are
// found in the same order and a stamp is the same value it always was. POSIX
// has nothing equivalent in one call: opendir/readdir give names only, stat
// gives the rest, and the wildcard has to be matched here.
// ---------------------------------------------------------------------------

#ifdef _WIN32

// crossplatform.cpp is compiled without windows.h on the GL3 platform (common.h
// only includes it for the D3D9 one), and this section is the Win32 half.
#define NOMINMAX
#include <windows.h>

static time_t
FileTimeToTime(const FILETIME *fileTime)
{
	unsigned long long ticks = ((unsigned long long)fileTime->dwHighDateTime << 32) |
		fileTime->dwLowDateTime;
	// 100ns units since 1601, and 11644473600 seconds between then and 1970
	if(ticks == 0)
		return 0;
	return (time_t)(ticks / 10000000ULL - 11644473600ULL);
}

static const char *
BaseName(const char *path)
{
	const char *slash = strrchr(path, '\\');
	const char *other = strrchr(path, '/');
	if(other != nil && (slash == nil || other > slash))
		slash = other;
	return slash == nil ? path : slash + 1;
}

static void
FillFileInfo(CPFileInfo *info, const char *name, unsigned long long size,
             unsigned long long stamp, time_t modified, bool directory)
{
	snprintf(info->name, sizeof(info->name), "%s", name);
	info->size = directory ? 0 : size;
	info->stamp = stamp;
	info->modified = modified;
	info->directory = directory;
}

struct CPDirectoryState {
	HANDLE handle;
	WIN32_FIND_DATAA find;
	bool first;
};

#else

#include <ctype.h>
#include <errno.h>

// The game's paths use backslashes because its data files do; POSIX only knows
// '/', so that is the one place the separator is translated.
static void
ToHostPath(char *out, size_t outSize, const char *path)
{
	size_t i = 0;
	for(; path[i] != '\0' && i + 1 < outSize; i++)
		out[i] = path[i] == '\\' ? '/' : path[i];
	out[i] = '\0';
}

static const char *
BaseName(const char *path)
{
	const char *slash = strrchr(path, '\\');
	const char *other = strrchr(path, '/');
	if(other != nil && (slash == nil || other > slash))
		slash = other;
	return slash == nil ? path : slash + 1;
}

static unsigned long long
StatStamp(const struct stat *st)
{
#ifdef __APPLE__
	unsigned long nsec = st->st_mtimespec.tv_nsec;
#else
	unsigned long nsec = st->st_mtim.tv_nsec;
#endif
	return (unsigned long long)st->st_mtime * 1000000000ULL + nsec;
}

static void
FillFileInfo(CPFileInfo *info, const char *name, const struct stat *st)
{
	bool directory = S_ISDIR(st->st_mode);
	snprintf(info->name, sizeof(info->name), "%s", name);
	info->size = directory ? 0 : (unsigned long long)st->st_size;
	info->stamp = StatStamp(st);
	info->modified = st->st_mtime;
	info->directory = directory;
}

// FindFirstFile matches case-insensitively on Windows, so a pattern and a name
// are compared that way here too, or a mod with README.TXT would only be found
// on one of the platforms.
static bool
MatchName(const char *pattern, const char *name)
{
	// Win32 treats "*.*" as "*", which is why a file without an extension is
	// still found; the callers rely on that.
	if(strcmp(pattern, "*") == 0 || strcmp(pattern, "*.*") == 0)
		return true;

	const char *star = nil;
	const char *resume = nil;
	while(*name != '\0'){
		if(*pattern == '?' ||
		   (*pattern != '\0' && *pattern != '*' && tolower((unsigned char)*pattern) == tolower((unsigned char)*name))){
			pattern++;
			name++;
			continue;
		}
		if(*pattern == '*'){
			star = pattern++;
			resume = name;
			continue;
		}
		if(star != nil){
			pattern = star + 1;
			name = ++resume;
			continue;
		}
		return false;
	}
	while(*pattern == '*')
		pattern++;
	return *pattern == '\0';
}

struct CPDirectoryState {
	DIR *dir;
	char directory[MAX_PATH];
	char pattern[MAX_PATH];
};

#endif

bool
CPGetFileInfo(const char *path, CPFileInfo *info)
{
	if(path == nil || info == nil)
		return false;

#ifdef _WIN32
	WIN32_FILE_ATTRIBUTE_DATA data;
	if(!GetFileAttributesExA(path, GetFileExInfoStandard, &data))
		return false;

	FillFileInfo(info, BaseName(path),
	             ((unsigned long long)data.nFileSizeHigh << 32) | data.nFileSizeLow,
	             ((unsigned long long)data.ftLastWriteTime.dwHighDateTime << 32) |
	                 data.ftLastWriteTime.dwLowDateTime,
	             FileTimeToTime(&data.ftLastWriteTime),
	             (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
	return true;
#else
	char host[MAX_PATH];
	ToHostPath(host, sizeof(host), path);

	struct stat st;
	if(stat(host, &st) != 0)
		return false;

	FillFileInfo(info, BaseName(path), &st);
	return true;
#endif
}

bool
CPFileExists(const char *path)
{
	CPFileInfo info;
	return CPGetFileInfo(path, &info);
}

bool
CPMakeDirectory(const char *path)
{
#ifdef _WIN32
	return CreateDirectoryA(path, nil) != 0;
#else
	char host[MAX_PATH];
	ToHostPath(host, sizeof(host), path);
	return mkdir(host, 0755) == 0 || errno == EEXIST;
#endif
}

void
CPHostPath(const char *path, char *out, size_t outSize)
{
	if(outSize == 0)
		return;
#ifdef _WIN32
	snprintf(out, outSize, "%s", path);
#else
	ToHostPath(out, outSize, path);
#endif
}

int
cpstricmp(const char *str1, const char *str2)
{
#ifdef _WIN32
	return _stricmp(str1, str2);
#else
	return strcasecmp(str1, str2);
#endif
}

#if !defined(_WIN32) && (defined(__linux__) || defined(__APPLE__))

#ifdef __APPLE__
#include <crt_externs.h>
#endif

// An argument that contains a space has to be quoted again, or the parser in
// ModLoader would split it: the platform hands the arguments over already
// split, and that parser takes a command line.
static void
AppendArgument(std::string &line, const std::string &argument)
{
	if(!line.empty())
		line += ' ';
	if(argument.find_first_of(" \t") == std::string::npos){
		line += argument;
		return;
	}
	line += '"';
	line += argument;
	line += '"';
}

#endif

const char *
CPCommandLine(void)
{
#ifdef _WIN32
	return GetCommandLineA();
#elif defined(__linux__)
	// The arguments are the process' own, NUL separated, in this file.
	static bool built;
	static std::string line;
	if(built)
		return line.c_str();
	built = true;

	FILE *file = fopen("/proc/self/cmdline", "rb");
	if(file == nil)
		return nil;

	std::string argument;
	bool any = false;
	for(;;){
		int c = fgetc(file);
		if(c == EOF || c == '\0'){
			if(any)
				AppendArgument(line, argument);
			argument.clear();
			any = false;
			if(c == EOF)
				break;
			continue;
		}
		argument += (char)c;
		any = true;
	}
	fclose(file);
	return line.c_str();
#elif defined(__APPLE__)
	static bool built;
	static std::string line;
	if(built)
		return line.c_str();
	built = true;

	int argc = *_NSGetArgc();
	char **argv = *_NSGetArgv();
	if(argc <= 0 || argv == nil)
		return nil;

	// argv[0] is the program, which the parser does not need
	for(int i = 1; i < argc; i++)
		AppendArgument(line, argv[i]);
	return line.c_str();
#else
	// No way to reach the arguments here; the loader keeps its defaults.
	return nil;
#endif
}

CPDirectoryIterator::CPDirectoryIterator(const char *directory, const char *pattern)
{
	memset(&m_entry, 0, sizeof(m_entry));

#ifdef _WIN32
	CPDirectoryState *state = new CPDirectoryState;
	state->handle = INVALID_HANDLE_VALUE;
	state->first = true;
	m_state = state;

	char findPattern[MAX_PATH * 2];
	if(directory == nil || directory[0] == '\0')
		snprintf(findPattern, sizeof(findPattern), "%s", pattern);
	else
		snprintf(findPattern, sizeof(findPattern), "%s\\%s", directory, pattern);

	// the first entry is the one FindFirstFileA already read
	state->handle = FindFirstFileA(findPattern, &state->find);
#else
	CPDirectoryState *state = new CPDirectoryState;
	state->dir = nil;
	ToHostPath(state->directory, sizeof(state->directory),
	           directory == nil ? "." : directory);
	snprintf(state->pattern, sizeof(state->pattern), "%s",
	         pattern == nil ? "*" : pattern);
	m_state = state;

	state->dir = opendir(state->directory);
#endif
}

CPDirectoryIterator::~CPDirectoryIterator(void)
{
#ifdef _WIN32
	CPDirectoryState *state = (CPDirectoryState *)m_state;
	if(state != nil){
		if(state->handle != INVALID_HANDLE_VALUE)
			FindClose(state->handle);
		delete state;
	}
#else
	CPDirectoryState *state = (CPDirectoryState *)m_state;
	if(state != nil){
		if(state->dir != nil)
			closedir(state->dir);
		delete state;
	}
#endif
}

bool
CPDirectoryIterator::Next(void)
{
#ifdef _WIN32
	CPDirectoryState *state = (CPDirectoryState *)m_state;
	if(state->handle == INVALID_HANDLE_VALUE)
		return false;

	for(;;){
		if(state->first)
			state->first = false;
		else if(!FindNextFileA(state->handle, &state->find))
			return false;

		// FindFirstFile hands out the dot entries; no caller wants them, and
		// opendir's are skipped on the POSIX side too
		if(strcmp(state->find.cFileName, ".") == 0 ||
		   strcmp(state->find.cFileName, "..") == 0)
			continue;
		break;
	}

	FillFileInfo(&m_entry, state->find.cFileName,
	             ((unsigned long long)state->find.nFileSizeHigh << 32) |
	                 state->find.nFileSizeLow,
	             ((unsigned long long)state->find.ftLastWriteTime.dwHighDateTime << 32) |
	                 state->find.ftLastWriteTime.dwLowDateTime,
	             FileTimeToTime(&state->find.ftLastWriteTime),
	             (state->find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
	return true;
#else
	CPDirectoryState *state = (CPDirectoryState *)m_state;
	if(state->dir == nil)
		return false;

	struct dirent *file;
	while((file = readdir(state->dir)) != nil){
		if(strcmp(file->d_name, ".") == 0 || strcmp(file->d_name, "..") == 0)
			continue;
		if(!MatchName(state->pattern, file->d_name))
			continue;

		char path[MAX_PATH * 2];
		snprintf(path, sizeof(path), "%s/%s", state->directory, file->d_name);

		struct stat st;
		// an entry that disappeared between readdir and here is skipped, and
		// so is one we may not stat: FindFirstFile would not have listed it
		if(stat(path, &st) != 0)
			continue;

		FillFileInfo(&m_entry, file->d_name, &st);
		return true;
	}
	return false;
#endif
}

// Because wchar length differs between platforms.
wchar*
AllocUnicode(const char* src)
{
	wchar *dst = (wchar*)malloc(strlen(src)*2 + 2);
	wchar *i = dst;
	while((*i++ = (unsigned char)*src++) != '\0');
	return dst;
}

// Funcs/features from Windows that we need on other platforms
#ifndef _WIN32
char *strupr(char *s) {
    char* tmp = s;

    for (;*tmp;++tmp) {
        *tmp = toupper((unsigned char) *tmp);
    }

    return s;
}
char *strlwr(char *s) {
    char* tmp = s;

    for (;*tmp;++tmp) {
        *tmp = tolower((unsigned char) *tmp);
    }

    return s;
}

char *trim(char *s) {
    char *ptr;
    if (!s)
        return NULL;   // handle NULL string
    if (!*s)
        return s;      // handle empty string
    for (ptr = s + strlen(s) - 1; (ptr >= s) && isspace(*ptr); --ptr);
    ptr[1] = '\0';
    return s;
}

FILE* _fcaseopen(char const* filename, char const* mode)
{
    FILE* result;
    char* real = casepath(filename);
    if (!real)
        result = fopen(filename, mode);
    else {
        result = fopen(real, mode);
        free(real);
    }
    return result;
}

int _caserename(const char *old_filename, const char *new_filename)
{
    int result;
    char *real_old = casepath(old_filename);
    char *real_new = casepath(new_filename);

    // hack so we don't even try to rename it to new_filename if it already exists
    if (!real_new) {
        free(real_old);
        return -1;
    }

    if (!real_old)
        result = rename(old_filename, real_new);
    else
        result = rename(real_old, real_new);

    free(real_old);
    free(real_new);

    return result;
}

// Case-insensitivity on linux (from https://github.com/OneSadCookie/fcaseopen)
// Returned string should freed manually (if exists)
char* casepath(char const* path, bool checkPathFirst)
{
    if (checkPathFirst && access(path, F_OK) != -1) {
        // File path is correct
        return nil;
    }

    size_t l = strlen(path);
    char* p = (char*)alloca(l + 1);
    char* out = (char*)malloc(l + 3); // for extra ./
    strcpy(p, path);

    // my addon: linux doesn't handle filenames with spaces at the end nicely
    p = trim(p);

    size_t rl = 0;

    DIR* d;
    char* c;

    #if defined(__SWITCH__) || defined(PSP2)
    if( (c = strstr(p, ":/")) != NULL) // scheme used by some environments, eg. switch, vita
    {
        size_t deviceNameOffset = c - p + 3;
        char* deviceNamePath = (char*)alloca(deviceNameOffset + 1);
        strlcpy(deviceNamePath, p, deviceNameOffset);
        deviceNamePath[deviceNameOffset] = 0;
        d = opendir(deviceNamePath);
        p = c + 1;
    }
    else
    #endif
#if defined(ANDROID) // TODO: Android is fuck!!!
    char cwd[MAX_PATH];
    getcwd(cwd, sizeof(cwd));

    char* pos = strstr(p, CFileMgr::GetRootDirName());
    if (pos != NULL) {
        pos += strlen(CFileMgr::GetRootDirName());
        p = pos;
    }
    d = opendir(cwd);
    out[0] = '.';
    out[1] = 0;
    rl = 1;
#else
    if (p[0] == '/' || p[0] == '\\')
    {
        d = opendir("/");
    }
    else
    {
        d = opendir(".");
        out[0] = '.';
        out[1] = 0;
        rl = 1;
    }
#endif

    bool cantProceed = false; // just convert slashes in what's left in string, don't correct case of letters(because we can't)
    bool mayBeTrailingSlash = false;

    while (c = strsep(&p, "/\\"))
    {
        // May be trailing slash(allow), slash at the start(avoid), or multiple slashes(avoid)
        if (*c == '\0')
        {
            mayBeTrailingSlash = true;
            continue;
        } else {
            mayBeTrailingSlash = false;
        }

        out[rl] = '/';
        rl += 1;
        out[rl] = 0;

        if (cantProceed)
        {
            strcpy(out + rl, c);
            rl += strlen(c);
            continue;
        }

        struct dirent* e;
        while (e = readdir(d))
        {
            if (strcasecmp(c, e->d_name) == 0)
            {
                strcpy(out + rl, e->d_name);
                int reportedLen = (int)strlen(e->d_name);
                rl += reportedLen;
                assert(reportedLen == strlen(c) && "casepath: This is not good at all");

                closedir(d);
                d = opendir(out);

                // Either it wasn't a folder, or permission error, I/O error etc.
                if (!d) {
                    cantProceed = true;
                }

                break;
            }
        }

        if (!e)
        {
            debug("casepath couldn't find dir/file \"%s\", full path was %s\n", c, path);
            // No match, add original name and continue converting further slashes.
            strcpy(out + rl, c);
            rl += strlen(c);
            cantProceed = true;
        }
    }

    if (d) closedir(d);
    if (mayBeTrailingSlash) {
        out[rl] = '/';  rl += 1;
        out[rl] = '\0';
    }

    if (rl > l + 2) {
        debug("\n\ncasepath: Corrected path length is longer then original+2:\n\tOriginal: %s (%zu chars)\n\tCorrected: %s (%zu chars)\n\n", path, l, out, rl);
    }
    return out;
}
#endif

#if !defined(_MSC_VER) && !defined(__CWCC__)
char *strdate(char *buf) {
	time_t timestamp;
	time(&timestamp);
	tm *localTm = localtime(&timestamp);
	strftime(buf, 10, "%m/%d/%y", localTm);
	return buf;
}

char *_strdate(char *buf) {
	return strdate(buf);
}
#endif

#ifdef __SWITCH__
/* Taken from glibc */
char *realpath(const char *name, char *resolved)
{
   char *rpath, *dest = NULL;
   const char *start, *end, *rpath_limit;
   long int path_max;

   /* As per Single Unix Specification V2 we must return an error if
      either parameter is a null pointer.  We extend this to allow
      the RESOLVED parameter to be NULL in case the we are expected to
      allocate the room for the return value.  */
   if (!name)
      return NULL;

   /* As per Single Unix Specification V2 we must return an error if
      the name argument points to an empty string.  */
   if (name[0] == '\0')
      return NULL;

#ifdef PATH_MAX
   path_max = PATH_MAX;
#else
   path_max = pathconf(name, _PC_PATH_MAX);
   if (path_max <= 0)
      path_max = 1024;
#endif

   if (!resolved)
   {
      rpath = (char*)malloc(path_max);
      if (!rpath)
         return NULL;
   }
   else
      rpath = resolved;
   rpath_limit = rpath + path_max;

   if (name[0] != '/')
   {
      if (!getcwd(rpath, path_max))
      {
         rpath[0] = '\0';
         goto error;
      }
      dest = (char*)memchr(rpath, '\0', path_max);
   }
   else
   {
      rpath[0] = '/';
      dest = rpath + 1;
   }

   for (start = end = name; *start; start = end)
   {
      /* Skip sequence of multiple path-separators.  */
      while (*start == '/')
         ++start;

      /* Find end of path component.  */
      for (end = start; *end && *end != '/'; ++end)
         /* Nothing.  */;

      if (end - start == 0)
         break;
      else if (end - start == 1 && start[0] == '.')
         /* nothing */;
      else if (end - start == 2 && start[0] == '.' && start[1] == '.')
      {
         /* Back up to previous component, ignore if at root already.  */
         if (dest > rpath + 1)
            while ((--dest)[-1] != '/')
               ;
      }
      else
      {
         size_t new_size;

         if (dest[-1] != '/')
            *dest++ = '/';

         if (dest + (end - start) >= rpath_limit)
         {
            ptrdiff_t dest_offset = dest - rpath;
            char *new_rpath;

            if (resolved)
            {
               if (dest > rpath + 1)
                  dest--;
               *dest = '\0';
               goto error;
            }
            new_size = rpath_limit - rpath;
            if (end - start + 1 > path_max)
               new_size += end - start + 1;
            else
               new_size += path_max;
            new_rpath = (char *)realloc(rpath, new_size);
            if (!new_rpath)
               goto error;
            rpath = new_rpath;
            rpath_limit = rpath + new_size;

            dest = rpath + dest_offset;
         }

         dest = (char*)memcpy(dest, start, end - start);
         *dest = '\0';
      }
   }
   if (dest > rpath + 1 && dest[-1] == '/')
      --dest;
   *dest = '\0';

   return rpath;

error:
   if (!resolved)
      free(rpath);
   return NULL;
}

ssize_t readlink (const char * __path, char * __buf, size_t __buflen)
{
   errno = ENOSYS;
   return -1;
}
#endif
