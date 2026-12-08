#ifndef __GTA_POOLARRAY_H__
#define __GTA_POOLARRAY_H__

#include "Pool.h"

// One array that reserves the address range it may ever need and commits it in
// chunks as the game asks for entries. The ceiling is fixed when the array is
// reserved; nothing ever moves, so callers keep pointers into it.
template <typename T> class CPoolArray {
  static constexpr size_t PAGE_SIZE = 4096;

  static constexpr size_t PageRound(size_t bytes) {
    return (bytes + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
  }

  T *m_data = nil;            // reserved range, entry 0 is the array
  int32 m_committed = 0;      // entries whose bytes are committed
  int32 m_capacity = 0;       // entries the reserve covers
  int32 m_chunk = 1;          // entries one Ensure commits at least
  size_t m_pageCommitted = 0; // bytes of the reserve committed, in whole pages

public:
  CPoolArray() = default;

  // The reserve happens once: a level reload asks for the same ceiling again
  // and must not get a second range. A ceiling of zero is nothing to reserve,
  // so the caller hears about it here instead of on the first Ensure.
  [[nodiscard]] bool Reserve(int32 capacity, int32 chunk) {
    if (m_data)
      return true;
    if (capacity <= 0)
      return false;
    m_data = (T *)PoolReserve(sizeof(T) * (size_t)capacity);
    if (m_data == nil)
      return false;
    m_capacity = capacity;
    m_chunk = Max(chunk, 1);
    return true;
  }

  // Commits up to count entries, a chunk at a time. False only means the
  // budget refused the pages; the entries committed so far stay usable and the
  // next call picks up from there.
  [[nodiscard]] bool Ensure(int32 count) {
    if (count <= m_committed)
      return true;
    if (m_data == nil)
      return false;

    const int32 next = Min(Max(count, m_committed + m_chunk), m_capacity);
    // Commit whole pages, from the watermark up: the entries a chunk asks for
    // share their last page with the chunk after it, and a half committed page
    // could not be handed to the system again later.
    const size_t want = PageRound((size_t)next * sizeof(T));
    if (want > m_pageCommitted) {
      if (!PoolCommit(m_data, m_pageCommitted, want - m_pageCommitted))
        return false;
      m_pageCommitted = want;
    }
    m_committed = next;
    return true;
  }

  // Gives the pages above `keep` entries back to the budget. The entries there
  // belong to something the owner has shut down (a level or a mod reload), so
  // nothing may read them until Ensure commits them again; the page the last
  // kept entry sits on stays.
  void ReleaseAbove(int32 keep) {
    if (m_data == nil)
      return;
    const size_t from = PageRound((size_t)keep * sizeof(T));
    if (from >= m_pageCommitted)
      return;
    if (!PoolDecommit(m_data, from, m_pageCommitted - from))
      return;
    m_pageCommitted = from;
    if (m_committed > keep)
      m_committed = keep;
  }

  // An entry that was never committed is not readable, so this hands out the
  // address only; the caller ensures the count first.
  T *Get(int32 index) {
    return index >= 0 && index < m_capacity ? &m_data[index] : nil;
  }
  T &operator[](int32 index) { return m_data[index]; }
  int32 GetCommitted(void) const { return m_committed; }
  int32 GetCapacity(void) const { return m_capacity; }
  T *GetBase(void) const { return m_data; }

  // Entries are never given back one at a time: an array only goes away whole,
  // when its owner rebuilds it. The committed pages are settled with the budget
  // first, the way CPool::Flush does, or the release would leave them debited.
  void Release(void) {
    if (m_data == nil)
      return;
    if (m_pageCommitted > 0)
      PoolDecommit(m_data, 0, m_pageCommitted);
    PoolRelease(m_data);
    m_data = nil;
    m_committed = 0;
    m_capacity = 0;
    m_pageCommitted = 0;
  }
};

#endif // __GTA_POOLARRAY_H__
