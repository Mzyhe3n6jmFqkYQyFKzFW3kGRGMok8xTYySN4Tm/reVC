#include "common.h"
#include "crossplatform.h"
#include "ModWatch.h"

#include <atomic>
#include <chrono>
#include <string>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <pthread.h>
#include <thread>

#ifdef __linux__
#include <errno.h>
#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <map>
#endif
#endif

// How deep the watch follows folders. Mods are at most a few levels deep
// (mods/<mod>/models/...), and a limit is what stops a self-referencing
// symlink from turning the walk into an endless one.
#define WATCH_MAX_DEPTH 12

// Written by the watch thread, read by the game thread once a frame. The event
// counter is what makes the hand-over race-free: the thread bumps it after it
// has stored the time, and the game only takes the change it actually saw.
static std::atomic<unsigned long long> s_lastChangeMs;
static std::atomic<unsigned long long> s_events;
static std::atomic<bool> s_stop;
static unsigned long long s_handledEvents; // game thread only
static bool s_running;
static std::string s_directory;

#ifndef _WIN32
static pthread_t s_thread;
static bool s_threadStarted;
#endif

static unsigned long long NowMs(void) {
  using namespace std::chrono;
  static const steady_clock::time_point start = steady_clock::now();
  const auto since = steady_clock::now() - start;
  return (unsigned long long)duration_cast<milliseconds>(since).count();
}

// The one place a change is recorded, whichever backend noticed it.
static void ReportChange(void) {
  s_lastChangeMs.store(NowMs());
  s_events.fetch_add(1);
}

bool ModWatchTakeChange(unsigned int settleMs) {
  if (!s_running)
    return false;

  unsigned long long events = s_events.load();
  if (events == s_handledEvents)
    return false;

  // a mod being copied in is not a reload yet: wait for the writes to stop
  if (NowMs() - s_lastChangeMs.load() < settleMs)
    return false;

  s_handledEvents = events;
  return true;
}

#ifdef _WIN32

// ReadDirectoryChangesW blocks until something happens, which is what this
// thread is for. The call cannot be interrupted, so the thread ends with the
// process; that is how the watch has always stopped on Windows.
static DWORD WINAPI WatchThreadProc(void *) {
  HANDLE dir =
      CreateFileA(s_directory.c_str(), FILE_LIST_DIRECTORY,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nil,
                  OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nil);
  if (dir == INVALID_HANDLE_VALUE) {
    debug("mods: cannot watch %s\n", s_directory.c_str());
    return 0;
  }

  char buffer[4096];
  DWORD returned;
  while (ReadDirectoryChangesW(
      dir, buffer, sizeof(buffer), TRUE,
      FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
          FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
      &returned, nil, nil))
    ReportChange();

  CloseHandle(dir);
  return 0;
}

static void StartThread(void) {
  HANDLE thread = CreateThread(nil, 0, WatchThreadProc, nil, 0, nil);
  s_running = thread != nil;
  // the watch thread is never waited for, so its handle is not needed
  if (thread != nil)
    CloseHandle(thread);
  else
    debug("mods: cannot watch %s\n", s_directory.c_str());
}

static void StopThread(void) {
  // Nothing to join: the blocking call above has no way to be cancelled
  // without overlapped I/O, and the process is going away anyway.
  s_running = false;
}

#else

// One number for a whole folder tree: the stamps of its folders and how many
// entries each of them holds. That catches a file being added, removed,
// renamed or written in any of them, which is what the fallback below needs.
static unsigned long long TreeStamp(const std::string &path, int depth) {
  CPFileInfo info;
  if (!CPGetFileInfo(path.c_str(), &info))
    return 0;

  unsigned long long stamp = info.stamp;
  if (depth >= WATCH_MAX_DEPTH)
    return stamp;

  unsigned int entries = 0;
  for (CPDirectoryIterator it(path.c_str()); it.Next();) {
    entries++;
    if (it.Entry().directory)
      stamp = stamp * 31 + TreeStamp(path + "/" + it.Entry().name, depth + 1);
  }
  return stamp * 31 + entries;
}

// For a system with no notification API, or one that could not be opened:
// compare the tree once a second and report what moved.
static void PollLoop(void) {
  unsigned long long last = TreeStamp(s_directory, 0);
  while (!s_stop.load()) {
    // in slices, so a stop does not wait out the whole second
    for (int i = 0; i < 10 && !s_stop.load(); i++)
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (s_stop.load())
      break;

    unsigned long long now = TreeStamp(s_directory, 0);
    if (now != last) {
      last = now;
      ReportChange();
    }
  }
}

#ifdef __linux__

// inotify is not recursive the way ReadDirectoryChangesW(bWatchSubtree=TRUE)
// is, so every folder under the root gets its own watch.
static void AddTree(int fd, std::map<int, std::string> &paths,
                    const std::string &dir, int depth) {
  int wd = inotify_add_watch(fd, dir.c_str(),
                             IN_CREATE | IN_DELETE | IN_MODIFY | IN_ATTRIB |
                                 IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE);
  if (wd >= 0)
    paths[wd] = dir;

  if (depth >= WATCH_MAX_DEPTH)
    return;
  for (CPDirectoryIterator it(dir.c_str()); it.Next();)
    if (it.Entry().directory)
      AddTree(fd, paths, dir + "/" + it.Entry().name, depth + 1);
}

static void *WatchThreadMain(void *) {
  int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
  if (fd < 0) {
    debug("mods: inotify is not available, polling %s\n", s_directory.c_str());
    PollLoop();
    return nil;
  }

  std::map<int, std::string> paths;
  AddTree(fd, paths, s_directory, 0);

  char buffer[4096];
  while (!s_stop.load()) {
    struct pollfd waiting;
    waiting.fd = fd;
    waiting.events = POLLIN;
    waiting.revents = 0;

    // The timeout is what lets a stop through: the thread waits in poll
    // with a deadline instead of in a read that never returns.
    if (poll(&waiting, 1, 500) <= 0)
      continue;

    ssize_t got = read(fd, buffer, sizeof(buffer));
    if (got <= 0)
      continue;

    bool changed = false;
    for (char *at = buffer; at < buffer + got;) {
      const struct inotify_event *event = (const struct inotify_event *)at;
      at += sizeof(struct inotify_event) + event->len;

      if (event->mask & IN_IGNORED) {
        paths.erase(event->wd);
        continue;
      }
      if (event->mask & IN_Q_OVERFLOW) {
        changed = true;
        continue;
      }

      // A folder that just appeared needs its own watch, or a mod
      // unpacked into it would only be noticed by this one event.
      if ((event->mask & (IN_CREATE | IN_MOVED_TO)) &&
          (event->mask & IN_ISDIR)) {
        std::map<int, std::string>::iterator it = paths.find(event->wd);
        if (it != paths.end() && event->len > 0)
          AddTree(fd, paths, it->second + "/" + event->name, 1);
      }
      changed = true;
    }

    if (changed)
      ReportChange();
  }

  close(fd);
  return nil;
}

#else

// No notification API on this platform: the polling loop is the whole backend.
static void *WatchThreadMain(void *) {
  PollLoop();
  return nil;
}

#endif // __linux__

static void StartThread(void) {
  s_threadStarted = pthread_create(&s_thread, nil, WatchThreadMain, nil) == 0;
  s_running = s_threadStarted;
  if (!s_threadStarted)
    debug("mods: cannot watch %s\n", s_directory.c_str());
}

// Both POSIX backends are a thread that waits in a poll-like call with a
// deadline, so a stop only has to set the flag and wait for it to come back.
static void StopThread(void) {
  if (s_threadStarted) {
    s_stop.store(true);
    pthread_join(s_thread, nil);
    s_threadStarted = false;
  }
  s_stop.store(false);
  s_running = false;
}

#endif // _WIN32

void ModWatchStart(const char *directory) {
  if (s_running)
    return;

  s_directory = directory;
  s_stop.store(false);
  s_handledEvents = s_events.load();
  s_lastChangeMs.store(0);
  StartThread();
}

void ModWatchStop(void) {
  if (!s_running)
    return;
  StopThread();
}
