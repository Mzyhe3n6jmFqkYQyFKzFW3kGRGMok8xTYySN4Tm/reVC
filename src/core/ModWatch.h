#ifndef __MODWATCH_H__
#define __MODWATCH_H__

// Watches a folder tree and remembers when it last changed, so the mod loader
// can reload once the writes have stopped instead of in the middle of a copy.
//
// The backend is per platform and lives in ModWatch.cpp: ReadDirectoryChangesW
// on Windows, inotify on Linux, and a one-second walk of the folder stamps
// where there is neither. The caller only starts it, asks whether it is time to
// reload, and stops it again.

// Starts watching `directory` and every folder under it. Does nothing if a
// watch is already running; a failure is logged and leaves the watch stopped.
void ModWatchStart(const char *directory);

// Stops the watch and waits for its thread. Safe to call without a start, and
// called on shutdown so nothing is left running while the process tears down.
void ModWatchStop(void);

// True once the tree changed and the last change is at least `settleMs` old,
// which is what keeps a copy in progress from counting as a finished mod. It
// clears the pending change, so one reload per settle period.
bool ModWatchTakeChange(unsigned int settleMs);

#endif
