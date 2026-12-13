// The diagnostics the Windows build gets from skel/win/crashdump.cpp, for the
// platforms that have no minidump: the same four entry points, a text file in
// dmps/ and the call stack glibc can walk without a symbol server.
//
// There is no symbolicator here on purpose. A report that says which frames
// were running, written from inside the signal handler with nothing but
// backtrace(), is what turns "it crashed" into a place to look; resolving those
// frames to file and line is addr2line's job on the binary that produced the
// dump, and doing it here would need a debug-info reader inside the crashing
// process.
#include "common.h"

#ifndef _WIN32

#include "win/crashdump.h"

#include <execinfo.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

namespace {

bool s_inCrashHandler;

// `mkdir -p`, without the shell: the report has to be writable from a signal
// handler, where spawning anything is not allowed.
void EnsureFolder(const char *path) {
  if (mkdir(path, 0755) != 0) {
    // EEXIST is the normal case. Anything else leaves the folder missing and
    // the file below fails on its own, with fopen's errno in the log.
  }
}

void Timestamp(char *out, size_t size) {
  struct timeval tv;
  gettimeofday(&tv, nil);
  struct tm tm;
  localtime_r(&tv.tv_sec, &tm);
  snprintf(out, size, "%04d%02d%02d_%02d%02d%02d", tm.tm_year + 1900,
           tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
}

// The caller's stack, innermost frame first. Two frames are dropped: this
// function and whoever asked for the report.
void WriteStack(FILE *f) {
  void *frames[64];
  int count = backtrace(frames, (int)(sizeof(frames) / sizeof(frames[0])));
  for (int i = 0; i < count; i++)
    fprintf(f, "#%02d %p\n", i, frames[i]);
}

void WriteDump(FILE *f, const char *reason, bool withState) {
  fprintf(f, "reVC crash\nreason: %s\n\n", reason ? reason : "(none)");
  // The game state is read only where the caller is ordinary code: it walks
  // the world's pools and prints through stdio, neither of which is safe from
  // a signal handler.
  if (withState)
    WriteGameStateForCrash(f);
  fprintf(f, "\nstack:\n");
  fflush(f);
  WriteStack(f);
}

// A text file, not a dump: the reason, the game state and the frames. The one
// thing worth keeping from the Windows report is that it is written once, so a
// fault inside the handler does not recurse.
void WriteDumpToDisk(const char *reason, bool withState) {
  if (s_inCrashHandler)
    return;
  s_inCrashHandler = true;

  EnsureFolder(REVC_DUMP_DIR);

  char stamp[32];
  Timestamp(stamp, sizeof(stamp));

  char path[128];
  snprintf(path, sizeof(path), "%s/crash_%s.txt", REVC_DUMP_DIR, stamp);
  FILE *f = fopen(path, "w");
  if (f) {
    WriteDump(f, reason, withState);
    fclose(f);
  }

  // The same lines on stderr: a run started from a terminal should not have to
  // be told where the file went.
  fprintf(stderr, "reVC: crash report written to %s\n", path);
  s_inCrashHandler = false;
}

void CrashHandler(int sig) {
  static const char *names[] = {"?", "SIGHUP", "SIGINT", "SIGQUIT", "SIGILL",
                                "SIGTRAP", "SIGABRT", "SIGBUS", "SIGFPE"};
  const char *name = (sig >= 0 && sig < (int)(sizeof(names) / sizeof(names[0])))
                         ? names[sig]
                         : "signal";
  char reason[64];
  snprintf(reason, sizeof(reason), "%s (%d)", name, sig);
  WriteDumpToDisk(reason, false);
  _exit(1);
}

} // namespace

void SetupDiagnostics(void) {
  EnsureFolder(REVC_LOG_DIR);
  EnsureFolder(REVC_DUMP_DIR);

  // The logger owns the run's log file, exactly as on Windows.
  Log::Init(REVC_LOG_DIR);

  InstallCrashHandler();
}

void InstallCrashHandler(void) {
  EnsureFolder(REVC_DUMP_DIR);

  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = CrashHandler;
  sigemptyset(&sa.sa_mask);
  // SA_NODEFER: the report is written from the handler itself, and a fault
  // inside it must reach the handler again rather than be swallowed by the
  // mask - s_inCrashHandler is what stops the recursion, not the signal mask.
  sa.sa_flags = SA_NODEFER | SA_RESETHAND;
  sigaction(SIGSEGV, &sa, nil);
  sigaction(SIGBUS, &sa, nil);
  sigaction(SIGFPE, &sa, nil);
  sigaction(SIGABRT, &sa, nil);
  sigaction(SIGILL, &sa, nil);
}

void WriteCrashDumpNow(const char *reason) {
  WriteDumpToDisk(reason, true);
}

void LogStack(const char *reason) {
  fprintf(stdout, "[DBG]: stack: %s\n", reason ? reason : "(none)");
  WriteGameStateForCrash(stdout);
  fflush(stdout);
  WriteStack(stdout);
  fflush(stdout);
}

#endif
