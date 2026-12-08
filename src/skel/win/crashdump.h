#ifndef __CRASHDUMP_H__
#define __CRASHDUMP_H__

#include <stdio.h>

// Everything the game writes for diagnostics goes into its own folder next to
// the exe, so the game directory stays clean and a report never gets mixed up
// with the game files.
#define REVC_LOG_DIR "logs"
#define REVC_DUMP_DIR "dmps"

// Creates logs/ and dmps/, installs the crash handler and sends the debug
// output to logs/revc_<date>_<time>.log. Called once at startup, before
// anything else runs.
void SetupDiagnostics(void);

// Writes crash_<timestamp>.dmp and crash_<timestamp>.txt into REVC_DUMP_DIR
// when the game dies, so a crash can be analysed without catching the dialog.
void InstallCrashHandler(void);
void WriteCrashDumpNow(const char *reason);

// Writes the caller's stack into the log, for a guard that caught something
// wrong but did not crash yet.
void LogStack(const char *reason);

// Where the game was when the report was written. Defined by the game
// (main.cpp) because the zone table lives there; only reads, so the exception
// filter can call it, and it says so itself when no level is loaded.
void WriteGameStateForCrash(FILE *f);

#endif
