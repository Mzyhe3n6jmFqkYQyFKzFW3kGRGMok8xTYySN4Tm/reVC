#ifndef __CRASHDUMP_H__
#define __CRASHDUMP_H__

// Writes crash_<timestamp>.dmp and crash_<timestamp>.txt next to the exe when
// the game dies, so a crash can be analysed without catching the dialog.
void InstallCrashHandler(void);
void WriteCrashDumpNow(const char *reason);

#endif
