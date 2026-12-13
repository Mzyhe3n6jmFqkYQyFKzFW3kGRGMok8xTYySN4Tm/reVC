#ifndef __GTA_PATHCASE_H__
#define __GTA_PATHCASE_H__

// Case correction for reads on a case-sensitive filesystem.
//
// This is a unit of its own on purpose: it knows nothing about the engine, the
// log or the game folder, so the walk can be built and run on its own against a
// scratch directory (utils/pathcase_test.cpp). The engine reaches it from
// casepath() in crossplatform.cpp.
//
// Windows does not use any of this: its filesystem folds case itself.

// Where the walk reports a component it could not find. The engine points this
// at its log; nil, the default, keeps it silent.
extern void (*PathCaseLog)(const char *format, ...);

// `path`, with every component spelled the way the directories under `startDir`
// list it and with '/' between components.
//
// `startDir` is the directory the walk begins in, and `prefix` is what the
// answer starts with before its first component: "." for a path relative to the
// current directory (answered as "./x/y"), "" for one that starts at the
// filesystem root (answered as "/x/y").
//
// Returns nil when `path` is already reachable as given and
// `checkAlreadyCorrect` is set, otherwise a malloc'd string for the caller to
// free.
char *PathCaseResolve(const char *path, const char *startDir, const char *prefix,
                      bool checkAlreadyCorrect);

#endif // __GTA_PATHCASE_H__
