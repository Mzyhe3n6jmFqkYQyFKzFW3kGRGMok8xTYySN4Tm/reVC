#ifndef __GTA_LOG_H__
#define __GTA_LOG_H__

// The game's log. spdlog is the backend: one rotating file sink and one in-game
// console sink, shared by a logger per category, so a line the file gets and a
// line the console shows are the same text.
//
// Line format, which the tooling in tools/ parses:
//
//   [DBG]: message
//   [ERROR]: message
//
// The marker stays at the start of the line, and a message from a category
// other than the default carries that category right after it:
//
//   [DBG]: [streaming] load: island 12 ms
//
// The testbridge category is the exception: its lines keep the bare marker so
// the bridge tools, which split the log on "[DBG]: " and expect the message to
// begin with "testbridge: ", keep reading them unchanged. A line written from a
// thread other than the main one ends with its thread id, "(t1234)".

enum eLogCategory {
  LOGCAT_DEFAULT = 0,
  LOGCAT_RENDERER,
  LOGCAT_STREAMING,
  LOGCAT_SCRIPT,
  LOGCAT_AUDIO,
  LOGCAT_LOD,
  LOGCAT_MODS,
  LOGCAT_TESTBRIDGE,
  LOGCAT_COUNT
};

enum eLogLevel {
  LOGLEVEL_TRACE = 0,
  LOGLEVEL_DEBUG,
  LOGLEVEL_INFO,
  LOGLEVEL_WARN,
  LOGLEVEL_ERROR,
  LOGLEVEL_OFF,
  LOGLEVEL_COUNT
};

namespace Log {

// Opens the sinks and reads [Debug] LogLevel and [Debug] LogFile. `logDir` is
// where a run's log goes when the setting does not name a file. Until this has
// run a message is written to stdout, so nothing from before the settings are
// read is lost.
void Init(const char *logDir);
void Shutdown(void);
bool IsReady(void);

// One line. `format` is printf style; a trailing newline is optional and does
// not double up, because the sink adds its own.
void Write(eLogCategory cat, eLogLevel level, const char *format, ...);

void SetLevel(eLogLevel level);
eLogLevel Level(void);
bool ParseLevel(const char *name, eLogLevel *out);
const char *LevelName(eLogLevel level);
const char *CategoryName(eLogCategory cat);
const char *FilePath(void);
// What [Debug] LogFile holds (the path, or a strftime template), which is what
// the settings write back.
const char *FileSetting(void);

// The console sink. A logger may be called from a worker thread (the LOD
// workers are), so the writing side only queues: the frame drains the queue on
// the thread that draws the window.
typedef void (*ConsoleSinkFn)(eLogLevel level, const char *text);
void DrainConsole(ConsoleSinkFn fn);

} // namespace Log

#endif
