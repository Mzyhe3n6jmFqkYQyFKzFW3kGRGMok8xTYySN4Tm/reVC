#ifndef __GTA_POOL_H__
#define __GTA_POOL_H__

#include <bit>
#include <new>

// Pool storage helpers, implemented in PoolHeap.cpp so windows.h (and its
// GetObject/min/max macros) never reaches the headers that define the stores.
// A store reserves the address range it may ever need and commits the 4 KB
// pages it actually uses, against one shared budget.
void *PoolReserve(size_t bytes);
// Commits [offset, offset+bytes) of a reserve. Fails when the shared memory
// budget is used up, so a pool that cannot grow reports it instead of handing
// out memory.
bool PoolCommit(void *base, size_t offset, size_t bytes);
// Gives committed pages back to the system; the budget is credited for them.
bool PoolDecommit(void *base, size_t offset, size_t bytes);
// Releases a whole reserve. The pool settles the budget first, so this is a
// plain VirtualFree.
void PoolRelease(void *base);
// While the map is being rebuilt, the world still holds pointers into slots it
// just freed; the pools wait with their automatic trim until it is over.
void PoolSuspendAutoTrim(bool suspend);
bool PoolAutoTrimAllowed(void);
void PoolBudgetSetTotal(size_t bytes);
size_t PoolBudgetTotal(void);
size_t PoolBudgetUsed(void);
size_t PoolBudgetRwUsed(void);
size_t PoolBudgetVideoUsed(void);
size_t PoolBudgetAudioUsed(void);
// Streaming memory goes through the same account, and freeing it before a
// commit fails is what the evict hook is for.
void PoolBudgetAccount(int64 delta);
void PoolBudgetSetEvict(void (*fn)(size_t bytes));

// The slot count a pool has to reserve. The entries cannot move once they are
// handed out, so the range has to be known before the first allocation. On a
// 64-bit build the reserve is address space and costs nothing, so the ceiling
// is what the shared budget could ever commit; on a 32-bit build the reserve
// competes for a 2 GB space and stays the soft cap times four.
int32 PoolAutoCapacity(size_t entrySize, int32 softCap, int32 base);

#define POOLFLAG_ID 0x7f
#define POOLFLAG_ISFREE 0x80

template <typename T, typename U = T> class CPool {
  U *m_entries;
  uint8 *m_flags;
  int32 m_size;     // slots the game may use
  int32 m_capacity; // slots the reserve covers
  int32 m_allocPtr;
  int32 m_storedSize = 0;
  int32 m_used = 0;
  bool m_reserved;
  int32 m_growChunk = GROW_CHUNK;
  // The soft cap is the room a mod is expected to need: growing past it into
  // the capacity is still allowed while the shared budget has room, and the
  // pool says so once.
  int32 m_softCap;
  int32 m_baseSize;
  bool m_softLogged;
  const char *m_name;
  // Page table over the reserve, one counter per 4 KB page of entries. An
  // entry that straddles a page boundary counts on both pages, so a page is
  // only given back when nothing in it is alive. The counters are allocated as
  // the pool grows, because an automatic capacity can span billions of slots.
  int32 m_numPages = 0;  // pages the whole reserve spans
  int32 m_pageSlots = 0; // counters allocated so far
  uint16 *m_pageUsed = nil;
  uint8 *m_pageCommitted = nil;
  // Committed pages above the base that hold nothing; what a trim gives back.
  int32 m_freePages = 0;
  int32 m_deletesSinceTrim = 0;
  // The flag bytes committed so far: always a page-aligned prefix of m_flags.
  int32 m_flagsCommitted = 0;

  static constexpr int32 GROW_CHUNK = 2048;
  static constexpr int32 PAGE = 4096;

  static constexpr int32 PageOf(int32 entry) {
    return (int32)(((int64)entry * (int64)sizeof(U)) / PAGE);
  }
  static constexpr int32 LastPageOf(int32 entry) {
    return (int32)((((int64)entry + 1) * (int64)sizeof(U) - 1) / PAGE);
  }
  // The first page that holds no entry of the base pool: the base is what the
  // game starts with and is never given back.
  constexpr int32 FirstFreePage(void) const {
    return m_baseSize > 0 ? LastPageOf(m_baseSize - 1) + 1 : 0;
  }

  void ReservePages(int32 page) {
    if (page < m_pageSlots || !m_reserved)
      return;
    int32 next = (int32)std::bit_ceil((uint32)(page + 1 < 16 ? 16 : page + 1));
    if (next > m_numPages)
      next = m_numPages;
    if (next <= m_pageSlots)
      return;
    uint16 *used = new uint16[next];
    uint8 *committed = new uint8[next];
    for (int32 i = 0; i < next; i++) {
      used[i] = i < m_pageSlots ? m_pageUsed[i] : 0;
      committed[i] = i < m_pageSlots ? m_pageCommitted[i] : 0;
    }
    delete[] m_pageUsed;
    delete[] m_pageCommitted;
    m_pageUsed = used;
    m_pageCommitted = committed;
    m_pageSlots = next;
  }

  // Commits the pages [p0, p1). They become trimmable when nothing in them is
  // in use, which is what keeps "is there anything to give back" a counter.
  [[nodiscard]] bool CommitPages(int32 p0, int32 p1) {
#ifdef _WIN32
    if (!m_reserved || p1 <= p0)
      return true;
    // an index the caller should have rejected must not reach the page table
    if (p0 < 0)
      p0 = 0;
    if (p1 > m_numPages)
      p1 = m_numPages;
    ReservePages(p1 - 1);
    for (int32 p = p0; p < p1; p++) {
      if (m_pageCommitted[p])
        continue;
      if (!PoolCommit(m_entries, (size_t)p * PAGE, PAGE))
        return false;
      m_pageCommitted[p] = 1;
      if (m_pageUsed[p] == 0 && p >= FirstFreePage())
        m_freePages++;
    }
#else
    (void)p0;
    (void)p1;
#endif
    return true;
  }

  [[nodiscard]] bool CommitFlags(int32 entries) {
#ifdef _WIN32
    if (!m_reserved)
      return true;
    size_t want = ((size_t)entries + PAGE - 1) & ~(size_t)(PAGE - 1);
    if ((int32)want <= m_flagsCommitted)
      return true;
    if (!PoolCommit(m_flags, (size_t)m_flagsCommitted,
                    want - (size_t)m_flagsCommitted))
      return false;
    m_flagsCommitted = (int32)want;
#endif
    (void)entries;
    return true;
  }

  void ReleaseFlags(int32 entries) {
#ifdef _WIN32
    if (!m_reserved)
      return;
    size_t want = ((size_t)entries + PAGE - 1) & ~(size_t)(PAGE - 1);
    if ((int32)want >= m_flagsCommitted)
      return;
    if (PoolDecommit(m_flags, want, (size_t)m_flagsCommitted - want))
      m_flagsCommitted = (int32)want;
#endif
    (void)entries;
  }

  void AddEntryPages(int32 entry) {
    if (!m_reserved)
      return;
    ReservePages(LastPageOf(entry));
    for (int32 p = PageOf(entry); p <= LastPageOf(entry); p++)
      if (m_pageUsed[p]++ == 0 && m_pageCommitted[p] && p >= FirstFreePage() &&
          m_freePages > 0)
        m_freePages--;
  }

  void RemoveEntryPages(int32 entry) {
    if (!m_reserved)
      return;
    for (int32 p = PageOf(entry); p <= LastPageOf(entry); p++)
      if (m_pageUsed[p] > 0 && --m_pageUsed[p] == 0 && m_pageCommitted[p] &&
          p >= FirstFreePage())
        m_freePages++;
  }

  // Rebuilds the page counters from the flags, after something replaced them.
  void RecomputePages(void) {
    m_freePages = 0;
    m_used = 0;
    if (m_size <= 0)
      return;
    int32 usedTotal = 0;
    for (int32 i = 0; i < m_size; i++)
      if (!GetIsFree(i))
        usedTotal++;
    m_used = usedTotal;
    if (!m_reserved)
      return;
    ReservePages(LastPageOf(m_size - 1));
    for (int32 p = 0; p < m_pageSlots; p++)
      m_pageUsed[p] = 0;
    for (int32 i = 0; i < m_size; i++)
      if (!GetIsFree(i))
        for (int32 p = PageOf(i); p <= LastPageOf(i); p++)
          m_pageUsed[p]++;
    int32 first = FirstFreePage();
    for (int32 p = first; p < m_pageSlots; p++)
      if (m_pageCommitted[p] && m_pageUsed[p] == 0)
        m_freePages++;
  }

  // Give up to want wholly free pages above the base back, highest first.
  // Bounded so one call cannot turn into hundreds of syscalls inside a frame;
  // the caller comes back with the next delete.
  int32 ReleaseFreePages(int32 want) {
#ifdef _WIN32
    if (!m_reserved || want <= 0)
      return 0;
    int32 released = 0;
    int32 examined = 0;
    int32 maxExamined = want * 8 + 64;
    int32 first = FirstFreePage();
    // The free pages are next to the used part of the pool, not next to the
    // end of the reserve (which is mostly uncommitted): the scan starts at the
    // page holding the last usable slot.
    int32 lastPage = m_size > 0 ? LastPageOf(m_size - 1) : 0;
    for (int32 p = lastPage;
         p >= first && released < want && examined < maxExamined; p--) {
      examined++;
      if (!m_pageCommitted[p] || m_pageUsed[p] > 0)
        continue;
      if (PoolDecommit(m_entries, (size_t)p * PAGE, PAGE)) {
        m_pageCommitted[p] = 0;
        if (m_freePages > 0)
          m_freePages--;
        released++;
      }
    }
    return released;
#else
    (void)want;
    return 0;
#endif
  }

public:
  CPool(int32 size, const char *name, int32 capacity = 0, int32 growChunk = 0,
        int32 softCap = 0) {
    if (growChunk > 0)
      m_growChunk = growChunk;
    m_name = name;
    m_baseSize = size;
    m_softCap = softCap > 0 ? softCap : size;
    m_softLogged = false;
    if (capacity <= 0)
      capacity = PoolAutoCapacity(sizeof(U), m_softCap, size);
    if (capacity < size)
      capacity = size;
    m_capacity = capacity;
    m_size = size;
    m_allocPtr = -1;
    m_reserved = capacity > size;
    m_numPages =
        (int32)(((int64)capacity * (int64)sizeof(U) + PAGE - 1) / PAGE);
#ifdef _WIN32
    if (m_reserved) {
      m_entries = (U *)PoolReserve((size_t)capacity * sizeof(U));
      m_flags = (uint8 *)PoolReserve((size_t)capacity);
      if (m_entries == nil || m_flags == nil) {
        // a pool that cannot reserve anything reports itself full on the first
        // allocation, which the callers already handle, instead of faulting
        debug("%s: could not reserve %d slots\n", m_name, capacity);
        PoolRelease(m_entries);
        PoolRelease(m_flags);
        m_entries = nil;
        m_flags = nil;
        m_capacity = 0;
        m_size = 0;
        m_reserved = false;
        return;
      }
      if (size > 0 &&
          (!CommitPages(0, LastPageOf(size - 1) + 1) || !CommitFlags(size))) {
        // the base pool is not there, so nothing can be handed out: give the
        // reservation back and report full on the first allocation
        debug("%s: could not commit %d base slots\n", m_name, size);
        Flush();
        m_size = 0;
        return;
      }
    } else {
      m_entries = (U *)new uint8[sizeof(U) * size];
      m_flags = new uint8[size];
    }
#else
    m_entries = (U *)new uint8[sizeof(U) * capacity];
    m_flags = new uint8[capacity];
#endif
    for (int32 i = 0; i < m_size; i++) {
      SetId(i, 0);
      SetIsFree(i, true);
    }
  }

  // Grow the usable part of the pool. Returns false when the reserve is used
  // up or the budget has nothing left.
  [[nodiscard]] bool Grow(void) {
    if (m_size >= m_capacity)
      return false;
    int32 next = m_size + m_growChunk;
    if (next > m_capacity)
      next = m_capacity;
    // the flags go first: they are one byte per slot, and a trim can only reach
    // the pages of the usable part, so a big entry commit followed by a flag
    // commit that the budget refuses would pin megabytes no trim can find
    if (!CommitFlags(next))
      return false;
    if (!CommitPages(PageOf(m_size), LastPageOf(next - 1) + 1))
      return false;
    for (int32 i = m_size; i < next; i++) {
      SetId(i, 0);
      SetIsFree(i, true);
    }
    m_size = next;
    return true;
  }

  [[nodiscard]] bool GrowTo(int32 want) {
    while (m_size < want)
      if (!Grow())
        return false;
    return true;
  }

  int32 GetCapacity(void) const { return m_capacity; }

  // Shrink the usable part to the highest slot that is in use. Live entries are
  // never moved - the game keeps plain pointers into the pool - so this is the
  // only compaction a pool can do safely, and it is what lets the pages above
  // that slot, including a part-used last page, be given back.
  void ShrinkTail(void) {
#ifdef _WIN32
    if (!m_reserved || m_size <= m_baseSize)
      return;

    int32 last = -1;
    for (int32 i = m_size - 1; i >= 0; i--)
      if (!GetIsFree(i)) {
        last = i;
        break;
      }

    // Keep one growth chunk of free slots above the last one in use, so the
    // next allocations do not have to commit the same pages again, and only
    // shrink when the tail is clearly longer than that: a pool that hovers at
    // its high watermark must not decommit and commit every other frame.
    int32 keep = last + 1 > m_baseSize ? last + 1 : m_baseSize;
    if (m_size - keep < 2 * m_growChunk)
      return;
    int32 newSize = keep + m_growChunk;
    if (newSize >= m_size)
      return;

    // the page that holds newSize-1 may also hold entries above it, so the
    // first page that is wholly above the new size starts after it
    int32 firstPage = LastPageOf(newSize - 1) + 1;
    int32 lastPage = LastPageOf(m_size - 1);
    for (int32 p = firstPage; p <= lastPage; p++) {
      if (!m_pageCommitted[p] || m_pageUsed[p] > 0)
        continue;
      if (!PoolDecommit(m_entries, (size_t)p * PAGE, PAGE))
        continue;
      m_pageCommitted[p] = 0;
      if (p >= FirstFreePage() && m_freePages > 0)
        m_freePages--;
    }
    ReleaseFlags(newSize);
    debug("%s: %d slots above the last one in use were given back\n", m_name,
          m_size - newSize);
    m_size = newSize;
#else
    (void)0;
#endif
  }

  // Automatic trim: when a grown pool has a good amount of wholly free pages,
  // give all but a small reserve back. The reserve and the minimum size keep a
  // pool that hovers around its high watermark from decommitting and committing
  // the same pages every frame.
  void MaybeTrim(void) {
#ifdef _WIN32
    if (!m_reserved || m_size <= m_baseSize)
      return;
    if (!PoolAutoTrimAllowed())
      return;
    if (++m_deletesSinceTrim < 32)
      return;
    m_deletesSinceTrim = 0;
    // the last slot in use can drop a long way, and the pages above it are
    // worth more than any wholly free page below it
    ShrinkTail();
    if (m_freePages <= 0)
      return;
    if ((int64)m_freePages * PAGE < 64 * 1024)
      return;
    int32 keep = (16 * 1024) / PAGE;
    if (keep < 1)
      keep = 1;
    int32 want = m_freePages - keep;
    if (want > 64)
      want = 64; // a bounded number of syscalls per call
    if (want <= 0)
      return;

    int32 released = ReleaseFreePages(want);
    if (released > 0)
      debug("%s: %d KB given back\n", m_name, released * PAGE / 1024);
#endif
  }

  // Gives every wholly free page above the base pool back to the system. Called
  // when the map is rebuilt; during play the pool trims itself (MaybeTrim).
  void Trim(void) {
    if (!m_reserved || !PoolAutoTrimAllowed())
      return;
    ReleaseFreePages(m_freePages);
    ShrinkTail();
  }

  int GetId(int i) const { return m_flags[i] & POOLFLAG_ID; }

  bool GetIsFree(int i) const {
    // a slot index past the pool has no committed flags: free is the safe
    // answer, and it is what the callers do with an index they cannot use
    return !HasSlot(i) || !!(m_flags[i] & POOLFLAG_ISFREE);
  }

  void SetId(int i, int id) {
    m_flags[i] = (m_flags[i] & POOLFLAG_ISFREE) | (id & POOLFLAG_ID);
  }

  void SetIsFree(int i, bool isFree) {
    if (isFree)
      m_flags[i] |= POOLFLAG_ISFREE;
    else
      m_flags[i] &= ~POOLFLAG_ISFREE;
  }

  ~CPool() {
    Flush();
    delete[] m_pageUsed;
    delete[] m_pageCommitted;
    m_pageUsed = nil;
    m_pageCommitted = nil;
  }

  void Flush() {
    if (m_entries != nil) {
#ifdef _WIN32
      if (m_reserved) {
        // give the memory back before the reserve goes: the budget counts what
        // is committed, and a pool that is thrown away must not keep it
        for (int32 p = 0; p < m_pageSlots; p++) {
          if (!m_pageCommitted[p])
            continue;
          PoolDecommit(m_entries, (size_t)p * PAGE, PAGE);
          m_pageCommitted[p] = 0;
        }
        if (m_flagsCommitted > 0) {
          PoolDecommit(m_flags, 0, (size_t)m_flagsCommitted);
          m_flagsCommitted = 0;
        }
        PoolRelease(m_entries);
        PoolRelease(m_flags);
      } else {
        delete[] (uint8 *)m_entries;
        delete[] m_flags;
      }
#else
      delete[] (uint8 *)m_entries;
      delete[] m_flags;
#endif
      m_entries = nil;
      m_flags = nil;
      m_size = 0;
      m_capacity = 0;
      m_reserved = false;
      m_allocPtr = 0;
      m_freePages = 0;
      m_deletesSinceTrim = 0;
    }
  }

  int32 GetSize(void) const { return m_size; }
  // wholly free committed pages above the base pool: what a trim would return
  int32 GetNumFreePages(void) const { return m_freePages; }
  const char *GetName(void) const { return m_name; }

  // m_allocPtr is kept as a lower bound of the lowest free slot: New moves it
  // to the slot it just took, Delete moves it down to a slot that became free,
  // so nothing below it is free. Starting the search there returns exactly the
  // slot a scan from zero would, without walking every used entry first, which
  // is what made filling a big pool cost quadratic time.
  int32 FindFreeSlot(void) {
    int32 start = m_allocPtr > 0 ? m_allocPtr : 0;
    for (int32 i = start; i < m_size; i++)
      if (GetIsFree(i))
        return i;
    return -1;
  }

  T *New(void) {
    int32 i = FindFreeSlot();
    if (i < 0) {
      if (m_size >= m_softCap && !m_softLogged) {
        debug("%s: past its soft cap of %d, borrowing from the budget\n",
              m_name, m_softCap);
        m_softLogged = true;
      }
      if (!Grow())
        return nil;
      i = FindFreeSlot();
      if (i < 0)
        return nil;
    }
    // a page that was decommitted can hold free entries again: commit it
    // before handing one out
    if (!CommitPages(PageOf(i), LastPageOf(i) + 1))
      return nil;
    m_allocPtr = i;
    SetIsFree(m_allocPtr, false);
    m_used++;
    AddEntryPages(i);
    SetId(m_allocPtr, GetId(m_allocPtr) + 1);
    return (T *)&m_entries[m_allocPtr];
  }
  T *New(int32 handle) {
    int32 idx = handle >> 8;
    // a handle out of a save file or a script may name a slot this pool does
    // not have, or none at all
    if (idx < 0 || idx >= m_capacity)
      return nil;
    if (idx >= m_size && !GrowTo(idx + 1))
      return nil;
    if (!CommitPages(PageOf(idx), LastPageOf(idx) + 1))
      return nil;
    T *entry = (T *)&m_entries[idx];
    SetNotFreeAt(handle);
    return entry;
  }
  void SetNotFreeAt(int32 handle) {
    int32 idx = handle >> 8;
    if (idx < 0 || idx >= m_capacity)
      return;
    // the pool may have been shrunk since the handle was written
    if (idx >= m_size && !GrowTo(idx + 1))
      return;
    if (!CommitPages(PageOf(idx), LastPageOf(idx) + 1))
      return;
    if (GetIsFree(idx)) {
      m_used++;
      AddEntryPages(idx);
    }
    SetIsFree(idx, false);
    SetId(idx, handle & POOLFLAG_ID);
    for (m_allocPtr = 0; m_allocPtr < m_size; m_allocPtr++)
      if (GetIsFree(m_allocPtr))
        return;
  }
  void Delete(T *entry) {
    int i = GetJustIndex(entry);
    if (!GetIsFree(i)) {
      m_used--;
      // only an entry that was in use makes one more free slot
      RemoveEntryPages(i);
    }
    SetIsFree(i, true);
    if (i < m_allocPtr)
      m_allocPtr = i;
    MaybeTrim();
  }
  // A slot index that comes from a save file or a script may be past the end of
  // the pool, where the flags of that slot were never committed: say "free" and
  // "nothing there" rather than read the page.
  bool HasSlot(int32 i) const { return (uint32)i < (uint32)m_size; }
  T *GetSlot(int i) {
    return !HasSlot(i) || GetIsFree(i) ? nil : (T *)&m_entries[i];
  }
  T *GetAt(int handle) {
    int32 idx = handle >> 8;
    // a handle can outlive the slot it names: a save or a replay snapshot may
    // have been written while the pool was bigger than it is now
    if (handle == -1 || idx >= m_size)
      return nil;
    return m_flags[idx] == (handle & 0xFF) ? (T *)&m_entries[idx] : nil;
  }
  int32 GetIndex(T *entry) {
    int i = GetJustIndex_NoFreeAssert(entry);
    return m_flags[i] + (i << 8);
  }
  int32 GetJustIndex(T *entry) {
    int index = GetJustIndex_NoFreeAssert(entry);
    assert((U *)entry ==
           (U *)&m_entries[index]); // cast is unsafe - check required
    assert(!GetIsFree(index));
    return index;
  }
  int32 GetJustIndex_NoFreeAssert(T *entry) {
    auto index = (int32)((U *)entry - m_entries);
    // Please don't add unsafe assert here, because at least one func. use this
    // to check if entity is ped or vehicle.
    return index;
  }
  int32 GetNoOfUsedSpaces(void) const { return m_used; }
  void ClearStorage(uint8 *&flags, U *&entries) {
    delete[] flags;
    delete[] (uint8 *)entries;
    flags = nil;
    entries = nil;
  }
  uint32 GetMaxEntrySize() const { return sizeof(U); }
  // The pages a pool hands back to the system are not readable or writable any
  // more, and a snapshot taken by the replay spans them: copy a page only
  // where it is committed. A page that is not is entirely free, so the flags
  // that come back with the snapshot say free for it as well.
  void CopyCommittedPages(U *to, const U *from, int32 count) {
    size_t bytes = (size_t)count * sizeof(U);
    if (!m_reserved || m_pageSlots == 0) {
      memcpy(to, from, bytes);
      return;
    }
    for (int32 p = 0; p < m_pageSlots && (size_t)p * PAGE < bytes; p++) {
      if (!m_pageCommitted[p])
        continue;
      size_t offset = (size_t)p * PAGE;
      size_t n = bytes - offset < (size_t)PAGE ? bytes - offset : (size_t)PAGE;
      memcpy((uint8 *)to + offset, (const uint8 *)from + offset, n);
    }
  }
  void CopyBack(uint8 *&flags, U *&entries) {
    // the pool may have been trimmed since the snapshot was taken, so grow the
    // usable part back to what was stored before its entries go in again
    int32 n = m_storedSize > 0 ? m_storedSize : m_size;
    if (n > m_size && !GrowTo(n))
      n = m_size;
    // The pages the snapshot has used slots on may have been given back since
    // it was taken (the replay empties the pools while it plays), so commit
    // them first. The snapshot's own flags say which slots those are: doing
    // this after m_flags has been replaced would leave live slots over pages
    // that were never committed if the budget refused one.
    for (int32 i = 0; i < n; i++)
      if (!(flags[i] & POOLFLAG_ISFREE) &&
          !CommitPages(PageOf(i), LastPageOf(i) + 1)) {
        ClearStorage(flags, entries);
        return;
      }
    if (!CommitFlags(n)) {
      ClearStorage(flags, entries);
      return;
    }
    memcpy(m_flags, flags, sizeof(uint8) * n);
    CopyCommittedPages(m_entries, entries, n);
    debug("Size copied:%d (%d of %d)\n", sizeof(U) * n, n, m_size);
    RecomputePages();
    m_allocPtr = 0;
    ClearStorage(flags, entries);
    debug("CopyBack:%d (/%d)\n", GetNoOfUsedSpaces(),
          m_size); /* Assumed inlining */
  }
  void Store(uint8 *&flags, U *&entries) {
    m_storedSize = m_size;
    flags = (uint8 *)new uint8[sizeof(uint8) * m_size];
    entries = (U *)new uint8[sizeof(U) * m_size];
    memcpy(flags, m_flags, sizeof(uint8) * m_size);
    CopyCommittedPages(entries, m_entries, m_size);
    debug("Stored:%d (/%d)\n", GetNoOfUsedSpaces(),
          m_size); /* Assumed inlining */
  }
  int32 GetNoOfFreeSpaces() const { return GetSize() - GetNoOfUsedSpaces(); }
};

#endif // __GTA_POOL_H__
