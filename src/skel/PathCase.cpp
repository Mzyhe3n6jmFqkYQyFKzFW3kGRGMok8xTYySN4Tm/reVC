#include "PathCase.h"

#ifndef _WIN32

#include <assert.h>
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void (*PathCaseLog)(const char *format, ...) = NULL;

// True when a name has no uppercase letter in it, which is how "the lowercase
// spelling" is recognised among names that differ only in case.
static bool IsLowercaseName(const char *name) {
  for (; *name != '\0'; name++)
    if (isupper((unsigned char)*name))
      return false;
  return true;
}

// The spelling the open directory lists for one component:
//
//   1. a name that is entirely lowercase,
//   2. otherwise the name exactly as asked for,
//   3. otherwise the first name that is case-insensitively equal.
//
// 1 comes first because a tree can hold two names that differ only in case (a
// copy of a Windows install left next to a lowercase one, say), and the answer
// then has to be a decision instead of whatever readdir returned first: the
// lowercase name wins, so the same path resolves to the same file on every run
// and on every machine. 2 keeps a mixed-case tree that has only the one spelling
// resolving, including a request that is itself uppercase, which is what the
// game's own data files ask for. 3 is the old behaviour, for a tree whose names
// differ from the request in both length of case and order of listing.
static const char *PickComponent(DIR *d, const char *component) {
  const char *lower = NULL;
  const char *exact = NULL;
  const char *any = NULL;
  struct dirent *e;

  while ((e = readdir(d)) != NULL) {
    if (strcasecmp(component, e->d_name) != 0)
      continue;
    if (IsLowercaseName(e->d_name)) {
      lower = e->d_name;
      break; // nothing can beat this one
    }
    if (exact == NULL && strcmp(component, e->d_name) == 0)
      exact = e->d_name;
    if (any == NULL)
      any = e->d_name;
  }

  return lower != NULL ? lower : (exact != NULL ? exact : any);
}

char *PathCaseResolve(const char *path, const char *startDir, const char *prefix,
                      bool checkAlreadyCorrect) {
  if (checkAlreadyCorrect && access(path, F_OK) != -1)
    return NULL; // reachable exactly as given

  size_t l = strlen(path);

  // a trailing blank is not part of any name on a POSIX filesystem, and the
  // game's own readers never mean one
  size_t trimmed = l;
  while (trimmed > 0 && isspace((unsigned char)path[trimmed - 1]))
    trimmed--;

  char *p = (char *)malloc(trimmed + 1);
  char *out = (char *)malloc(l + 3); // the prefix plus a trailing slash
  if (p == NULL || out == NULL) {
    free(p);
    free(out);
    return NULL;
  }
  memcpy(p, path, trimmed);
  p[trimmed] = '\0';
  char *const wholePath = p; // strsep advances p, the copy is freed at the end

  size_t rl = strlen(prefix);
  strcpy(out, prefix);

  DIR *d = opendir(startDir);
  if (d == NULL) {
    free(wholePath);
    free(out);
    return NULL;
  }

  bool cantProceed = false; // a component was not found: convert the rest as given
  bool mayBeTrailingSlash = false;
  char *c;

  while ((c = strsep(&p, "/\\")) != NULL) {
    // May be trailing slash(allow), slash at the start(avoid), or multiple
    // slashes(avoid)
    if (*c == '\0') {
      mayBeTrailingSlash = true;
      continue;
    }
    mayBeTrailingSlash = false;

    out[rl] = '/';
    rl += 1;
    out[rl] = 0;

    if (cantProceed) {
      strcpy(out + rl, c);
      rl += strlen(c);
      continue;
    }

    const char *found = PickComponent(d, c);
    if (found == NULL) {
      if (PathCaseLog != NULL)
        PathCaseLog("casepath couldn't find dir/file \"%s\", full path was %s\n",
                    c, path);
      // No match, add original name and continue converting further slashes.
      strcpy(out + rl, c);
      rl += strlen(c);
      cantProceed = true;
      continue;
    }

    strcpy(out + rl, found);
    size_t reportedLen = strlen(found);
    rl += reportedLen;
    assert(reportedLen == strlen(c) && "casepath: This is not good at all");

    closedir(d);
    d = opendir(out);

    // Either it wasn't a folder, or permission error, I/O error etc.
    if (d == NULL)
      cantProceed = true;
  }

  if (d != NULL)
    closedir(d);

  if (mayBeTrailingSlash) {
    out[rl] = '/';
    rl += 1;
    out[rl] = '\0';
  }

  if (rl > l + 2 && PathCaseLog != NULL)
    PathCaseLog("casepath: corrected path is longer than the original + 2:\n"
                "\tOriginal: %s (%zu chars)\n\tCorrected: %s (%zu chars)\n",
                path, l, out, rl);

  free(wholePath);
  return out;
}

#endif // _WIN32
