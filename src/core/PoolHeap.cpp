#include "common.h"

// Pool storage helpers declared in Pool.h. They live in their own translation
// unit so windows.h (and its GetObject/min/max macros) never reaches the
// headers that define and use CPool.

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>

static size_t s_budgetTotal; // 0 = no budget
static size_t s_budgetUsed;
static size_t s_rwUsed;    // the part of s_budgetUsed that came from RenderWare
static size_t s_videoUsed; // native D3D9 textures and buffers
static size_t s_audioUsed; // sample banks and stream buffers the mixer holds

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

// A pool reserves the range it may ever use; nothing is committed until the
// game asks for it. Each store gets its own reservation rather than all of them
// sharing one pre-reserved arena: a reserve is address space only, so on a
// 64-bit build there is nothing to share, and on a 32-bit build a 4 GB arena
// could never be reserved anyway (it then fell back to exactly this).
void *PoolReserve(size_t bytes) {
  if (bytes == 0)
    return nil;
  // the pool reads and writes entries it has not committed yet only through
  // the pages it commits, so the reserve itself is readable
  return VirtualAlloc(0, bytes, MEM_RESERVE, PAGE_READWRITE);
}

void PoolRelease(void *base) {
  if (base == nil)
    return;
  // the budget was settled by the decommits that came before this
  VirtualFree(base, 0, MEM_RELEASE);
}

#else

size_t PoolBudgetTotal(void) { return 0; }
size_t PoolBudgetUsed(void) { return 0; }
size_t PoolBudgetRwUsed(void) { return 0; }
size_t PoolBudgetVideoUsed(void) { return 0; }
size_t PoolBudgetAudioUsed(void) { return 0; }

void PoolBudgetSetTotal(size_t bytes) { (void)bytes; }
void PoolBudgetAccount(int64 delta) { (void)delta; }

// librw accounts every RenderWare allocation through this one even where the
// budget below is not in use, and the audio layer calls the second; the
// non-Windows pools are plain heap allocations, so there is nothing to count.
extern "C" void PoolBudgetAccountRw(long long delta) { (void)delta; }
extern "C" void PoolBudgetAccountVideo(long long delta) { (void)delta; }
extern "C" void PoolBudgetAccountAudio(long long delta) { (void)delta; }

void PoolBudgetSetEvict(void (*fn)(size_t)) { (void)fn; }
void PoolSuspendAutoTrim(bool suspend) { (void)suspend; }

bool PoolAutoTrimAllowed(void) { return false; }

void *PoolReserve(size_t bytes) { return new uint8[bytes]; }

bool PoolCommit(void *base, size_t offset, size_t bytes) {
  (void)base;
  (void)offset;
  (void)bytes;
  return true;
}

bool PoolDecommit(void *base, size_t offset, size_t bytes) {
  (void)base;
  (void)offset;
  (void)bytes;
  return false;
}

void PoolRelease(void *base) { delete[] (uint8 *)base; }

#endif // _WIN32

// A pool cannot move its entries once they are handed out, so the whole range
// has to be reserved before the first allocation. On a 64-bit build that range
// is address space and costs nothing, which makes the shared budget the only
// limit worth having: a pool may commit what the budget could ever give it.
// On a 32-bit build the reserve competes with everything else in a 2 GB space,
// so it stays the room the caller asks for.
int32 PoolAutoCapacity(size_t entrySize, int32 softCap, int32 base) {
  const int32 fallback = softCap > 0 ? softCap * 4 : base;
  if constexpr (sizeof(void *) >= 8) {
    const size_t budget = PoolBudgetTotal();
    if (budget == 0)
      return fallback;
    // one flag byte per entry, so the entries and the flags together cannot
    // exceed the budget
    size_t entries = budget / (entrySize + 1);
    if (entries < (size_t)base)
      entries = base;
    // slots and page counters are int32
    if (entries > 0x3fffffffu)
      entries = 0x3fffffffu;
    return (int32)entries;
  } else {
    (void)entrySize;
    return fallback;
  }
}
