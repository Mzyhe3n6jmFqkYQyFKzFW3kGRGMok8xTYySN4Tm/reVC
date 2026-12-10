// spdlog comes first: common.h turns debug(), Error() and friends into macros,
// and spdlog's logger declares member functions with those names.
#include <spdlog/details/os.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/spdlog.h>

#include "common.h"

#include "Log.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// The backend writes the file and hands the same text to the in-game console.
// Both are spdlog sinks so a line goes through one formatter and one lock. The
// file sink puts the time in front of the message; the message itself is built
// in Write() so the marker the tools grep stays where it is.

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

bool ReadSettingStringFromFile(const char *file, const char *cat,
                               const char *key, char *out, int size);

namespace {

// Enough for one formatted message; anything longer is cut rather than
// rejected, since a log line is cheaper lost at the end than not at all.
#define LOG_LINE_MAX 2048
#define LOG_CONSOLE_MAX 4000
#define LOG_ROTATE_SIZE (8 * 1024 * 1024)
#define LOG_ROTATE_FILES 3

std::mutex s_consoleMutex;
std::deque<std::pair<eLogLevel, std::string>> s_consoleLines;

// Written from whatever thread logs, drained by the frame that draws the
// console. A worker thread must never touch the console itself.
void PushToConsole(eLogLevel level, const char *text, size_t length) {
  std::lock_guard<std::mutex> lock(s_consoleMutex);
  s_consoleLines.emplace_back(level, std::string(text, length));
  while (s_consoleLines.size() > LOG_CONSOLE_MAX)
    s_consoleLines.pop_front();
}

class ConsoleSink : public spdlog::sinks::base_sink<std::mutex> {
protected:
  void sink_it_(const spdlog::details::log_msg &msg) override {
    eLogLevel level = LOGLEVEL_INFO;
    switch (msg.level) {
    case spdlog::level::trace:
      level = LOGLEVEL_TRACE;
      break;
    case spdlog::level::debug:
      level = LOGLEVEL_DEBUG;
      break;
    case spdlog::level::info:
      level = LOGLEVEL_INFO;
      break;
    case spdlog::level::warn:
      level = LOGLEVEL_WARN;
      break;
    case spdlog::level::err:
    case spdlog::level::critical:
      level = LOGLEVEL_ERROR;
      break;
    default:
      break;
    }
    PushToConsole(level, msg.payload.data(), msg.payload.size());
  }

  void flush_() override {}
};

spdlog::level::level_enum ToSpd(eLogLevel level) {
  switch (level) {
  case LOGLEVEL_TRACE:
    return spdlog::level::trace;
  case LOGLEVEL_DEBUG:
    return spdlog::level::debug;
  case LOGLEVEL_INFO:
    return spdlog::level::info;
  case LOGLEVEL_WARN:
    return spdlog::level::warn;
  case LOGLEVEL_ERROR:
    return spdlog::level::err;
  default:
    return spdlog::level::off;
  }
}

const char *const kCategoryNames[LOGCAT_COUNT] = {
    "default", "renderer", "streaming", "script",
    "audio",   "lod",      "mods",      "testbridge",
};

const char *const kLevelNames[LOGLEVEL_COUNT] = {"trace", "debug", "info",
                                                 "warn",  "error", "off"};

// The marker is what tools/revc-mcp.py splits the log on, so it comes first.
const char *Marker(eLogLevel level) {
  switch (level) {
  case LOGLEVEL_TRACE:
    return "[TRACE]: ";
  case LOGLEVEL_DEBUG:
    return "[DBG]: ";
  case LOGLEVEL_INFO:
    return "[INFO]: ";
  case LOGLEVEL_WARN:
    return "[WARN]: ";
  case LOGLEVEL_ERROR:
    return "[ERROR]: ";
  default:
    return "[DBG]: ";
  }
}

eLogLevel s_level = LOGLEVEL_DEBUG;
bool s_ready;
char s_path[512];
char s_setting[512];
unsigned long s_mainThread;
std::vector<std::shared_ptr<spdlog::logger>> s_sinksOwners;
spdlog::logger *s_loggers[LOGCAT_COUNT];

void MakeDir(const char *dir) {
  if (dir == nil || dir[0] == '\0')
    return;
#ifdef _WIN32
  _mkdir(dir);
#else
  mkdir(dir, 0755);
#endif
}

// logs/revc_<date>_<time>.log: one file per run, the name carrying when it
// started, which is what the tools look for. The date is a strftime template so
// the setting can be written back as it is and still expand to a new name on
// the next run.
#define LOG_DEFAULT_FILE "logs/revc_%Y-%m-%d_%H-%M-%S.log"

void ExpandTemplate(char *out, size_t size, const char *pattern) {
  if (strchr(pattern, '%') == nil) {
    snprintf(out, size, "%s", pattern);
    return;
  }
  time_t now = time(nil);
  struct tm *parts = localtime(&now);
  if (parts == nil || strftime(out, size, pattern, parts) == 0)
    snprintf(out, size, "logs/revc.log");
}

} // namespace

bool Log::ParseLevel(const char *name, eLogLevel *out) {
  if (name == nil)
    return false;
  for (int i = 0; i < LOGLEVEL_COUNT; i++) {
    if (strcasecmp(name, kLevelNames[i]) == 0) {
      *out = (eLogLevel)i;
      return true;
    }
  }
  return false;
}

const char *Log::LevelName(eLogLevel level) {
  if (level < 0 || level >= LOGLEVEL_COUNT)
    return "debug";
  return kLevelNames[level];
}

const char *Log::CategoryName(eLogCategory cat) {
  if (cat < 0 || cat >= LOGCAT_COUNT)
    return "default";
  return kCategoryNames[cat];
}

eLogLevel Log::Level(void) { return s_level; }

bool Log::IsReady(void) { return s_ready; }

const char *Log::FilePath(void) { return s_path; }

// What [Debug] LogFile holds: the template, so the next run makes its own file.
const char *Log::FileSetting(void) {
  return s_setting[0] != '\0' ? s_setting : LOG_DEFAULT_FILE;
}

void Log::Init(const char *logDir) {
  if (s_ready)
    return;

  const char *dir = logDir != nil ? logDir : "logs";
  MakeDir(dir);

  // [Debug] LogFile may name the file outright; otherwise the run gets its own
  // name. A '%' in it is a strftime field, which is how the default stays one
  // file per run even though the setting is written back.
  s_setting[0] = '\0';
  ReadSettingStringFromFile("revc.toml", "Debug", "LogFile", s_setting,
                            sizeof(s_setting));
  if (s_setting[0] == '\0')
    snprintf(s_setting, sizeof(s_setting), "%s", LOG_DEFAULT_FILE);
  ExpandTemplate(s_path, sizeof(s_path), s_setting);
  char *slash = strrchr(s_path, '/');
  if (slash != nil) {
    char parent[512];
    snprintf(parent, sizeof(parent), "%.*s", (int)(slash - s_path), s_path);
    MakeDir(parent);
  }

  char levelName[32];
  levelName[0] = '\0';
  ReadSettingStringFromFile("revc.toml", "Debug", "LogLevel", levelName,
                            sizeof(levelName));
  eLogLevel level = LOGLEVEL_DEBUG;
  ParseLevel(levelName, &level);
  s_level = level;

  s_mainThread = spdlog::details::os::thread_id();

  try {
    std::vector<spdlog::sink_ptr> sinks;
    auto file = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
        s_path, LOG_ROTATE_SIZE, LOG_ROTATE_FILES);
    auto console = std::make_shared<ConsoleSink>();
    // The file carries when the line was written; the in-game console shows the
    // frame's own context and would only be crowded by a date on every row. The
    // marker stays at the start of the message either way, so the tools that
    // grep for it keep working.
    file->set_pattern("[%Y-%m-%d %H:%M:%S.%e] %v");
    console->set_pattern("%v");
    sinks.push_back(file);
    sinks.push_back(console);

    for (int i = 0; i < LOGCAT_COUNT; i++) {
      auto logger = std::make_shared<spdlog::logger>(
          kCategoryNames[i], sinks.begin(), sinks.end());
      logger->set_level(ToSpd(s_level));
      // A log that is read after a crash has to be on disk before the crash,
      // and the line rate here is a handful per frame at most.
      logger->flush_on(spdlog::level::trace);
      s_loggers[i] = logger.get();
      s_sinksOwners.push_back(logger);
    }
    spdlog::set_default_logger(s_sinksOwners[LOGCAT_DEFAULT]);
    s_ready = true;
  } catch (const spdlog::spdlog_ex &) {
    // No file, but the game keeps going and the fallback below still prints.
    s_ready = false;
  }
}

void Log::Shutdown(void) {
  if (!s_ready)
    return;
  for (int i = 0; i < LOGCAT_COUNT; i++)
    s_sinksOwners[i]->flush();
  spdlog::drop_all();
  s_sinksOwners.clear();
  for (int i = 0; i < LOGCAT_COUNT; i++)
    s_loggers[i] = nil;
  s_ready = false;
}

void Log::SetLevel(eLogLevel level) {
  s_level = level;
  for (int i = 0; i < LOGCAT_COUNT; i++)
    if (s_loggers[i] != nil)
      s_loggers[i]->set_level(ToSpd(level));
}

void Log::Write(eLogCategory cat, eLogLevel level, const char *format, ...) {
  if (format == nil || level == LOGLEVEL_OFF)
    return;
  if (cat < 0 || cat >= LOGCAT_COUNT)
    cat = LOGCAT_DEFAULT;

  char message[LOG_LINE_MAX];
  va_list va;
  va_start(va, format);
  vsnprintf(message, sizeof(message), format, va);
  va_end(va);
  message[sizeof(message) - 1] = '\0';

  // The sink adds the newline; the call sites that end their format with one
  // must not get a blank line between every entry.
  size_t length = strlen(message);
  while (length > 0 && (message[length - 1] == '\n' || message[length - 1] == '\r'))
    message[--length] = '\0';

  char line[LOG_LINE_MAX + 64];
  // The default and testbridge lines keep the bare marker; everything else
  // names its category, so a grep finds a subsystem and not just a level.
  const char *category = (cat == LOGCAT_DEFAULT || cat == LOGCAT_TESTBRIDGE)
                             ? ""
                             : kCategoryNames[cat];
  if (category[0] != '\0') {
    // The category tag is a prefix of the message, not of the line: the marker
    // stays the first thing on it.
    snprintf(line, sizeof(line), "%s[%s] %s", Marker(level), category,
             message);
  } else {
    snprintf(line, sizeof(line), "%s%s", Marker(level), message);
  }

  // A worker thread's line says which thread it came from: the LOD workers
  // write from their own pool and a line without a thread cannot be placed.
  unsigned long thread = spdlog::details::os::thread_id();
  if (s_ready && thread != s_mainThread) {
    size_t used = strlen(line);
    snprintf(line + used, sizeof(line) - used, " (t%lu)", thread);
  }

  if (s_ready && s_loggers[cat] != nil) {
    s_loggers[cat]->log(ToSpd(level), "{}", line);
    return;
  }

  // Before Init, or when the file could not be opened: stdout still has the
  // text, and SetupDiagnostics points it at the run's diagnostics file.
  printf("%s\n", line);
}

void Log::DrainConsole(ConsoleSinkFn fn) {
  if (fn == nil)
    return;
  std::deque<std::pair<eLogLevel, std::string>> pending;
  {
    std::lock_guard<std::mutex> lock(s_consoleMutex);
    pending.swap(s_consoleLines);
  }
  for (auto &line : pending)
    fn(line.first, line.second.c_str());
}
