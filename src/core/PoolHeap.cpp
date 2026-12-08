#include "common.h"

// Pool storage helpers declared in templates.h. They live in their own
// translation unit so windows.h (and its GetObject/min/max macros) never
// reaches the headers that define and use CPool.

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>

static size_t s_budgetTotal; // 0 = no budget
static size_t s_budgetUsed;
static size_t s_rwUsed;    // the part of s_budgetUsed that came from RenderWare
static size_t s_videoUsed; // native D3D9 textures and buffers
static size_t s_audioUsed; // sample banks and stream buffers the mixer holds

// One address range every growable store is carved from. Reserving it once is
// what makes the buffers share space instead of each reserving its own; the
// pages are still committed per store, against the budget above.
static uint8 *s_arenaBase;
static size_t s_arenaSize;
static size_t s_arenaUsed;
static bool s_arenaInitDone;

void PoolBudgetSetTotal(size_t bytes) { s_budgetTotal = bytes; }

size_t PoolBudgetTotal(void) { return s_budgetTotal; }
size_t PoolBudgetUsed(void) { return s_budgetUsed; }

// librw calls this for every Rw allocation through the wrapper in engine.cpp.
bool PoolDecommit(void *base, size_t offset, size_t bytes) {
  if (bytes == 0)
    return false;
  if (!VirtualFree((uint8 *)base + offset, bytes, MEM_DECOMMIT))
    return false;
  if (s_budgetUsed > bytes)
    s_budgetUsed -= bytes;
  else
    s_budgetUsed = 0;
  return true;
}

void PoolBudgetAccount(int64 delta);

extern "C" void PoolBudgetAccountRw(long long delta) {
  PoolBudgetAccount((int64)delta);
  if (delta > 0)
    s_rwUsed += (size_t)delta;
  else {
    size_t back = (size_t)(-delta);
    s_rwUsed = s_rwUsed > back ? s_rwUsed - back : 0;
  }
}

size_t PoolBudgetRwUsed(void) { return s_rwUsed; }

// Native D3D9 resources are reported by librw as they are created and released.
// They are part of what the process costs, so they count against the same
// budget; the pool's own commits are what actually asks for eviction.
extern "C" void PoolBudgetAccountVideo(long long delta) {
  if (delta > 0)
    s_videoUsed += (size_t)delta;
  else {
    size_t back = (size_t)(-delta);
    s_videoUsed = s_videoUsed > back ? s_videoUsed - back : 0;
  }
  PoolBudgetAccount((int64)delta);
}

size_t PoolBudgetVideoUsed(void) { return s_videoUsed; }

// The audio subsystem keeps its sample banks and decode buffers outside
// RenderWare; they are part of what the game holds, so they get their own line.
extern "C" void PoolBudgetAccountAudio(long long delta) {
  if (delta > 0)
    s_audioUsed += (size_t)delta;
  else {
    size_t back = (size_t)(-delta);
    s_audioUsed = s_audioUsed > back ? s_audioUsed - back : 0;
  }
  PoolBudgetAccount((int64)delta);
}

size_t PoolBudgetAudioUsed(void) { return s_audioUsed; }

void PoolBudgetAccount(int64 delta) {
  if (delta > 0)
    s_budgetUsed += (size_t)delta;
  else {
    size_t back = (size_t)(-delta);
    s_budgetUsed = s_budgetUsed > back ? s_budgetUsed - back : 0;
  }
}

static void (*s_evictHook)(size_t);
static bool s_evicting;

// Set while the map is being rebuilt: freed scene objects can still be reached
// from sector lists until the sweep, and giving their pages back would turn
// those reads into faults.
static bool s_autoTrimAllowed = true;

void PoolSuspendAutoTrim(bool suspend) { s_autoTrimAllowed = !suspend; }
bool PoolAutoTrimAllowed(void) { return s_autoTrimAllowed; }

void PoolBudgetSetEvict(void (*fn)(size_t)) { s_evictHook = fn; }

bool PoolCommit(void *base, size_t offset, size_t bytes) {
  if (bytes == 0)
    return true;
  if (s_budgetTotal && s_budgetUsed + bytes > s_budgetTotal) {
    // let the cache give memory back before refusing: freeing a streamed
    // model drops it from the same budget
    if (s_evictHook && !s_evicting) {
      s_evicting = true;
      s_evictHook(bytes);
      s_evicting = false;
    }
  }
  if (s_budgetTotal && s_budgetUsed + bytes > s_budgetTotal) {
    debug("memory budget: %u of %u MB used, %u KB refused\n",
          (uint32)(s_budgetUsed / (1024 * 1024)),
          (uint32)(s_budgetTotal / (1024 * 1024)), (uint32)(bytes / 1024));
    return false;
  }
  if (!VirtualAlloc((uint8 *)base + offset, bytes, MEM_COMMIT, PAGE_READWRITE))
    return false;
  s_budgetUsed += bytes;
  return true;
}

bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);

static void PoolArenaInit(void) {
  if (s_arenaInitDone)
    return;
  s_arenaInitDone = true;

  uint32 mb = 4096;
  ReadSettingFromFile("revc.toml", "Budgets", "ReserveMB", &mb);
  if (mb < 256)
    mb = 256;
  if (mb > 65536)
    mb = 65536;

  s_arenaSize = (size_t)mb * 1024 * 1024;
  s_arenaBase =
      (uint8 *)VirtualAlloc(0, s_arenaSize, MEM_RESERVE, PAGE_READWRITE);
  if (s_arenaBase == nil) {
    debug("pool arena: could not reserve %u MB, falling back to per-store "
          "reserves\n",
          mb);
    s_arenaSize = 0;
    return;
  }
  debug("pool arena: %u MB of address space\n", mb);
}

size_t PoolArenaTotal(void) { return s_arenaSize; }
size_t PoolArenaUsed(void) { return s_arenaUsed; }

void *PoolReserve(size_t bytes) {
  PoolArenaInit();

  if (s_arenaBase) {
    const size_t align = 0x10000; // 64 KB
    const size_t aligned = (bytes + align - 1) & ~(align - 1);
    if (s_arenaUsed + aligned <= s_arenaSize) {
      void *p = s_arenaBase + s_arenaUsed;
      s_arenaUsed += aligned;
      return p;
    }
    debug("pool arena: full, %u KB falls back to its own reserve\n",
          (uint32)(bytes / 1024));
  }

  return VirtualAlloc(0, bytes, MEM_RESERVE, PAGE_READWRITE);
}

void PoolRelease(void *base, bool reserved) {
  (void)reserved;
  if (base == nil)
    return;
  // arena blocks live until the process ends; they cannot be handed back
  // individually
  if (s_arenaBase && (uint8 *)base >= s_arenaBase &&
      (uint8 *)base < s_arenaBase + s_arenaSize)
    return;
  VirtualFree(base, 0, MEM_RELEASE);
}

#else

size_t PoolArenaTotal(void) { return 0; }
size_t PoolArenaUsed(void) { return 0; }

void *PoolReserve(size_t bytes) { return new uint8[bytes]; }

bool PoolCommit(void *base, size_t offset, size_t bytes) {
  (void)base;
  (void)offset;
  (void)bytes;
  return true;
}

void PoolRelease(void *base, bool reserved) {
  (void)reserved;
  delete[] (uint8 *)base;
}

#endif
