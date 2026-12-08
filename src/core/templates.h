#ifndef __GTA_TEMPLATES_H__
#define __GTA_TEMPLATES_H__

#include <new>

// A store of model infos. The ceiling comes from [Limits]; the entries are
// reserved as address space and constructed in chunks as the game needs them,
// so a bigger ceiling costs nothing until it is used. Addresses stay stable
// (the model info pointers are handed out), which is why this does not realloc.
template <typename T, int32 defaultSize> class CStore {
public:
  int32 allocPtr;
  int32 capacity;
  int32 made;
  T *store;

  CStore(void) : allocPtr(0), capacity(0), made(0), store(nil) {}

  void GrowTo(int32 want) {
    if (want <= made)
      return;
    int32 next = made + 256;
    if (next < want)
      next = want;
    if (next > capacity)
      next = capacity;
    if (!PoolCommit(store, (size_t)made * sizeof(T),
                    (size_t)(next - made) * sizeof(T)))
      return;
    for (int32 i = made; i < next; i++)
      new (&store[i]) T();
    made = next;
  }

  void Configure(int32 ceiling) {
    if (store)
      return;
    if (ceiling < defaultSize)
      ceiling = defaultSize;
    capacity = ceiling;
    store = (T *)PoolReserve(sizeof(T) * capacity);
    GrowTo(defaultSize < capacity ? defaultSize : capacity);
  }

  T *Alloc(void) {
    if (store == nil)
      Configure(defaultSize);
    if (allocPtr >= capacity) {
      printf("Store is full at %d entries\n", capacity);
      assert(0);
      // never hand out a slot past the end: the caller writes through it
      return &store[capacity - 1];
    }
    if (allocPtr >= made) {
      GrowTo(allocPtr + 1);
      // the budget may have refused the memory: the store cannot grow
      if (allocPtr >= made) {
        printf("Store has no room for another entry (budget)\n");
        return &store[(made > 0 ? made : 1) - 1];
      }
    }
    return &store[allocPtr++];
  }
  void Clear(void) { allocPtr = 0; }
  int32 GetIndex(T *item) {
    assert(item >= &store[0]);
    assert(item < &store[capacity]);
    return item - store;
  }
  int32 GetCapacity(void) const { return capacity; }
  T *GetItem(int32 index) {
    assert(index >= 0);
    assert(index < made);
    return &store[index];
  }
};

// Pool storage helpers, implemented in Pools.cpp (keeps windows.h out of
// headers)
void *PoolReserve(size_t bytes);
// Commits [offset, offset+bytes). Fails when the shared memory budget is used
// up, so a pool that cannot grow reports it instead of handing out memory.
bool PoolCommit(void *base, size_t offset, size_t bytes);
// While the map is being rebuilt, the world still holds pointers into slots it
// just freed; the pools wait with their automatic trim until it is over.
void PoolSuspendAutoTrim(bool suspend);
bool PoolAutoTrimAllowed(void);
bool PoolDecommit(void *base, size_t offset, size_t bytes);
void PoolRelease(void *base, bool reserved);
void PoolBudgetSetTotal(size_t bytes);
size_t PoolBudgetTotal(void);
size_t PoolBudgetUsed(void);
size_t PoolBudgetRwUsed(void);
size_t PoolBudgetVideoUsed(void);
size_t PoolBudgetAudioUsed(void);
size_t PoolArenaTotal(void);
size_t PoolArenaUsed(void);
// Streaming memory goes through the same account, and freeing it before a
// commit fails is what the evict hook is for.
void PoolBudgetAccount(int64 delta);
void PoolBudgetSetEvict(void (*fn)(size_t bytes));

#define POOLFLAG_ID 0x7f
#define POOLFLAG_ISFREE 0x80

template <typename T, typename U = T> class CPool {
  U *m_entries;
  uint8 *m_flags;
  int32 m_size;
  int32 m_capacity;
  int32 m_allocPtr;
  int32 m_storedSize = 0;
  int32 m_used = 0;
  bool m_reserved;
  int32 m_growChunk = GROW_CHUNK;
  // The soft cap is the room a mod is expected to need; growing past it into
  // the capacity is still allowed while the shared budget has room, and the
  // pool says so once.
  int32 m_softCap;
  int32 m_baseSize;
  bool m_softLogged;
  const char *m_name;
  // Page table: a page is the smallest run of entries that spans whole 4 KB
  // pages, so a page that is entirely free can be decommitted and committed
  // again later. This is what makes free space in the middle of a pool
  // returnable.
  int32 m_entriesPerPage = 0;
  int32 m_numPages = 0;
  uint16 *m_pageFree = nil;
  uint8 *m_pageCommitted = nil;
  // Committed pages above the base pool that are entirely free, so the check
  // for "is there anything to give back" is a counter and not a scan.
  int32 m_freePages = 0;
  int32 m_deletesSinceTrim = 0;

  // Pages are counted only above the base pool: the base is what the game
  // starts with and is never given back.
  int32 FirstPageAboveBase(void) const { return m_baseSize / m_entriesPerPage; }

  void AddFreeToPage(int32 page) {
    int32 before = m_pageFree[page];
    int32 after = before + 1;
    if (after > m_entriesPerPage)
      after = m_entriesPerPage;
    m_pageFree[page] = (uint16)after;
    if (page >= FirstPageAboveBase() && m_pageCommitted[page] &&
        before < m_entriesPerPage && after == m_entriesPerPage)
      m_freePages++;
  }

  void RemoveFreeFromPage(int32 page) {
    int32 before = m_pageFree[page];
    int32 after = before > 0 ? before - 1 : 0;
    m_pageFree[page] = (uint16)after;
    if (page >= FirstPageAboveBase() && m_pageCommitted[page] &&
        before == m_entriesPerPage && after < m_entriesPerPage &&
        m_freePages > 0)
      m_freePages--;
  }

  // Give up to want wholly free pages above the base back to the system,
  // highest first. Bounded so one call cannot turn into hundreds of syscalls
  // inside a frame; the caller comes back with the next delete.
  int32 ReleaseFreePages(int32 want) {
#ifdef _WIN32
    if (!m_reserved || want <= 0)
      return 0;
    int32 released = 0;
    int32 examined = 0;
    int32 maxExamined = want * 8 + 64;
    // The free pages are next to the used part of the pool, not next to the
    // end of the reserve, which is mostly unused.
    int32 lastPage = m_size > 0 ? (m_size - 1) / m_entriesPerPage : 0;
    for (int32 p = lastPage;
         p >= FirstPageAboveBase() && released < want && examined < maxExamined;
         p--) {
      examined++;
      if (!m_pageCommitted[p] || m_pageFree[p] < m_entriesPerPage)
        continue;
      if (PoolDecommit(m_entries, (size_t)p * m_entriesPerPage * sizeof(U),
                       (size_t)m_entriesPerPage * sizeof(U))) {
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

  // Rebuilds the page counters from the flags, after something replaced them.
  void RecomputePages(void) {
    m_freePages = 0;
    // the used counter comes from the same flags, so a snapshot that was put
    // back cannot leave it counting a different pool than the one it restored
    int32 usedTotal = 0;
    for (int32 p = 0; p < m_numPages; p++) {
      int32 used = 0;
      int32 first = p * m_entriesPerPage;
      int32 last = first + m_entriesPerPage;
      if (last > m_size)
        last = m_size;
      for (int32 i = first; i < last; i++)
        if (!GetIsFree(i))
          used++;
      usedTotal += used;
      m_pageFree[p] = (uint16)((last - first) - used);
      if (p >= FirstPageAboveBase() && m_pageCommitted[p] &&
          m_pageFree[p] >= m_entriesPerPage)
        m_freePages++;
    }
    m_used = usedTotal;
  }

  // Commit [from, to) so the extra slots can be used. Memory is reserved up
  // front and only becomes real when the pool actually grows into it.
  bool CommitRange(int32 from, int32 to) {
#ifdef _WIN32
    if (!m_reserved)
      return true;
    // flags first: if the budget runs out for the entries, only the flags
    // are left committed, which costs nothing but keeps the pool whole
    if (!PoolCommit(m_flags, (size_t)from, (size_t)(to - from)))
      return false;
    if (!PoolCommit(m_entries, (size_t)from * sizeof(U),
                    (size_t)(to - from) * sizeof(U)))
      return false;
    if (m_pageFree) {
      for (int32 i = from; i < to; i++) {
        int32 page = i / m_entriesPerPage;
        if (!m_pageCommitted[page])
          m_pageCommitted[page] = 1;
        AddFreeToPage(page);
      }
    }
    return true;
#else
    (void)from;
    (void)to;
    return true;
#endif
  }

  static const int32 GROW_CHUNK = 2048;

public:
  CPool(int32 size, const char *name, int32 capacity = 0, int32 growChunk = 0,
        int32 softCap = 0) {
    if (capacity < size)
      capacity = size;
    if (growChunk > 0)
      m_growChunk = growChunk;
    m_name = name;
    m_baseSize = size;
    m_softCap = softCap > 0 ? softCap : capacity;
    m_softLogged = false;
    m_capacity = capacity;
    m_size = size;
    m_allocPtr = -1;
    m_reserved = capacity > size;
#ifdef _WIN32
    if (m_reserved) {
      m_entries = (U *)PoolReserve((size_t)capacity * sizeof(U));
      m_flags = (uint8 *)PoolReserve((size_t)capacity);
      CommitRange(0, size);
    } else {
      m_entries = (U *)new uint8[sizeof(U) * size];
      m_flags = new uint8[size];
    }
#else
    m_entries = (U *)new uint8[sizeof(U) * capacity];
    m_flags = new uint8[capacity];
#endif
    for (int i = 0; i < m_size; i++) {
      SetId(i, 0);
      SetIsFree(i, true);
    }

    int32 pageBytes = 4096;
    while (pageBytes % (int32)sizeof(U))
      pageBytes += 4096;
    m_entriesPerPage = pageBytes / (int32)sizeof(U);
    m_numPages = m_capacity / m_entriesPerPage + 1;
    m_pageFree = new uint16[m_numPages];
    m_pageCommitted = new uint8[m_numPages];
    for (int32 p = 0; p < m_numPages; p++) {
      m_pageFree[p] = 0;
      m_pageCommitted[p] = 0;
    }
    for (int32 i = 0; i < m_size; i++) {
      m_pageFree[i / m_entriesPerPage]++;
      m_pageCommitted[i / m_entriesPerPage] = 1;
    }
  }

  // Grow the usable part of the pool. Returns false when the reserve is used
  // up.
  bool Grow(void) {
    if (m_size >= m_capacity)
      return false;
    int32 next = m_size + m_growChunk;
    if (next > m_capacity)
      next = m_capacity;
    if (!CommitRange(m_size, next))
      return false;
    for (int32 i = m_size; i < next; i++) {
      SetId(i, 0);
      SetIsFree(i, true);
    }
    m_size = next;
    return true;
  }

  bool GrowTo(int32 want) {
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
    for (int32 p = (m_size - 1) / m_entriesPerPage; p >= 0; p--) {
      if (m_pageFree[p] >= m_entriesPerPage)
        continue; // the whole page is free, nothing in it to keep
      int32 first = p * m_entriesPerPage;
      int32 end = first + m_entriesPerPage;
      if (end > m_size)
        end = m_size;
      for (int32 i = end - 1; i >= first; i--)
        if (!GetIsFree(i)) {
          last = i;
          break;
        }
      if (last >= 0)
        break;
    }

    // Keep one growth chunk of free slots above the last one in use, so the
    // next allocations do not have to commit the same pages again, and only
    // shrink when the tail is clearly longer than that: a pool that hovers at
    // its high watermark must not decommit and commit every other frame.
    int32 margin = m_growChunk;
    int32 minTail = 2 * m_growChunk;
    int32 keep = last + 1 > m_baseSize ? last + 1 : m_baseSize;
    if ((int64)m_size - keep < minTail)
      return;
    int64 want = (int64)keep + margin;
    int32 page = m_entriesPerPage;
    int32 newSize = (int32)(((want + page - 1) / page) * page);
    if (newSize > m_capacity)
      newSize = m_capacity;
    if (newSize >= m_size)
      return;

    for (int32 p = newSize / page; p < m_numPages; p++) {
      if (!m_pageCommitted[p])
        continue;
      if (m_pageFree[p] >= m_entriesPerPage && m_freePages > 0)
        m_freePages--;
      PoolDecommit(m_entries, (size_t)p * m_entriesPerPage * sizeof(U),
                   (size_t)m_entriesPerPage * sizeof(U));
      m_pageCommitted[p] = 0;
      m_pageFree[p] = 0;
    }
    debug("%s: %d slots above the last one in use were given back\n", m_name,
          m_size - newSize);
    m_size = newSize;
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

    const int32 pageBytes = m_entriesPerPage * (int32)sizeof(U);
    if ((int64)m_freePages * pageBytes < 64 * 1024)
      return;
    int32 keep = (16 * 1024) / pageBytes;
    if (keep < 1)
      keep = 1;
    int32 want = m_freePages - keep;
    if (want > 64)
      want = 64; // a bounded number of syscalls per call
    if (want <= 0)
      return;

    int32 released = ReleaseFreePages(want);
    if (released > 0)
      debug("%s: %d KB given back\n", m_name, released * pageBytes / 1024);
#endif
  }

  // Gives every wholly free page above the base pool back to the system. Called
  // when the map is rebuilt; during play the pool trims itself (MaybeTrim).
  void Trim(void) {
    if (!m_reserved)
      return;
    ReleaseFreePages(m_freePages);
    ShrinkTail();
  }

  int GetId(int i) const { return m_flags[i] & POOLFLAG_ID; }

  bool GetIsFree(int i) const { return !!(m_flags[i] & POOLFLAG_ISFREE); }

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
    delete[] m_pageFree;
    delete[] m_pageCommitted;
    m_pageFree = nil;
    m_pageCommitted = nil;
  }
  void Flush() {
    if (m_size > 0) {
#ifdef _WIN32
      if (m_reserved) {
        PoolRelease(m_entries, true);
        PoolRelease(m_flags, true);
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
    int32 page = i / m_entriesPerPage;
    if (!m_pageCommitted[page]) {
      int32 left = m_size - page * m_entriesPerPage;
      int32 count = m_entriesPerPage < left ? m_entriesPerPage : left;
      if (!PoolCommit(m_entries, (size_t)page * m_entriesPerPage * sizeof(U),
                      (size_t)count * sizeof(U)))
        return nil;
      m_pageCommitted[page] = 1;
    }
    m_allocPtr = i;
    SetIsFree(m_allocPtr, false);
    m_used++;
    RemoveFreeFromPage(i / m_entriesPerPage);
    SetId(m_allocPtr, GetId(m_allocPtr) + 1);
    return (T *)&m_entries[m_allocPtr];
  }
  T *New(int32 handle) {
    int32 idx = handle >> 8;
    if (idx >= m_size && !GrowTo(idx + 1))
      return nil;
    int32 page = idx / m_entriesPerPage;
    if (!m_pageCommitted[page]) {
      int32 left = m_size - page * m_entriesPerPage;
      int32 count = m_entriesPerPage < left ? m_entriesPerPage : left;
      if (!PoolCommit(m_entries, (size_t)page * m_entriesPerPage * sizeof(U),
                      (size_t)count * sizeof(U)))
        return nil;
      m_pageCommitted[page] = 1;
    }
    T *entry = (T *)&m_entries[idx];
    SetNotFreeAt(handle);
    return entry;
  }
  void SetNotFreeAt(int32 handle) {
    int32 idx = handle >> 8;
    // the pool may have been shrunk since the handle was written
    if (idx >= m_size && !GrowTo(idx + 1))
      return;
    if (GetIsFree(idx)) {
      m_used++;
      RemoveFreeFromPage(idx / m_entriesPerPage);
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
      AddFreeToPage(i / m_entriesPerPage);
    }
    SetIsFree(i, true);
    if (i < m_allocPtr)
      m_allocPtr = i;
    MaybeTrim();
  }
  T *GetSlot(int i) { return GetIsFree(i) ? nil : (T *)&m_entries[i]; }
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
    int index = ((U *)entry - m_entries);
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
  // The pages a pool hands back to the system are not readable or writable
  // any more, and a snapshot taken by the replay spans them: copy a page only
  // where it is committed. A page that is not is entirely free, so the flags
  // that come back with the snapshot say free for it as well.
  void CopyCommittedPages(U *to, const U *from, int32 count) {
    if (m_entriesPerPage <= 0 || m_numPages <= 0) {
      memcpy(to, from, sizeof(U) * count);
      return;
    }
    for (int32 p = 0; p < m_numPages && p * m_entriesPerPage < count; p++) {
      if (!m_pageCommitted[p])
        continue;
      int32 first = p * m_entriesPerPage;
      int32 end = first + m_entriesPerPage;
      if (end > count)
        end = count;
      memcpy(to + first, from + first, sizeof(U) * (end - first));
    }
  }
  void CopyBack(uint8 *&flags, U *&entries) {
    // the pool may have grown since the snapshot was taken, so only copy
    // what was stored and leave newer slots as they are
    int32 n = m_storedSize > 0 && m_storedSize < m_size ? m_storedSize : m_size;
    memcpy(m_flags, flags, sizeof(uint8) * n);
    // a page the snapshot has used slots on may have been given back since
    // it was taken (the replay empties the pools while it plays), so commit it
    // again before its entries go back
    if (m_entriesPerPage > 0 && m_numPages > 0) {
      for (int32 p = 0; p < m_numPages && p * m_entriesPerPage < n; p++) {
        if (m_pageCommitted[p])
          continue;
        int32 first = p * m_entriesPerPage;
        int32 end = first + m_entriesPerPage;
        if (end > n)
          end = n;
        bool used = false;
        for (int32 i = first; i < end && !used; i++)
          used = !GetIsFree(i);
        if (!used)
          continue;
        int32 left = m_size - first;
        int32 count = m_entriesPerPage < left ? m_entriesPerPage : left;
        if (PoolCommit(m_entries, (size_t)first * sizeof(U),
                       (size_t)count * sizeof(U)))
          m_pageCommitted[p] = 1;
      }
    }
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

template <typename T> class CLink {
public:
  T item;
  CLink<T> *prev;
  CLink<T> *next;

  void Insert(CLink<T> *link) {
    link->next = this->next;
    this->next->prev = link;
    link->prev = this;
    this->next = link;
  }
  void Remove(void) {
    this->prev->next = this->next;
    this->next->prev = this->prev;
  }
};

template <typename T> class CLinkList {
public:
  CLink<T> head, tail;
  CLink<T> freeHead, freeTail;
  CLink<T> *links;

  void Init(int n) {
    links = new CLink<T>[n];
    head.next = &tail;
    tail.prev = &head;
    freeHead.next = &freeTail;
    freeTail.prev = &freeHead;
    while (n--)
      freeHead.Insert(&links[n]);
  }
  void Shutdown(void) {
    delete[] links;
    links = nil;
  }
  void Clear(void) {
    while (head.next != &tail)
      Remove(head.next);
  }
  CLink<T> *Insert(T const &item) {
    CLink<T> *node = freeHead.next;
    if (node == &freeTail)
      return nil;
    node->item = item;
    node->Remove(); // remove from free list
    head.Insert(node);
    return node;
  }
  CLink<T> *InsertSorted(T const &item) {
    CLink<T> *sort;
    for (sort = head.next; sort != &tail; sort = sort->next)
      if (sort->item.sort >= item.sort)
        break;
    CLink<T> *node = freeHead.next;
    if (node == &freeTail)
      return nil;
    node->item = item;
    node->Remove(); // remove from free list
    sort->prev->Insert(node);
    return node;
  }
  void Remove(CLink<T> *link) {
    link->Remove();        // remove from list
    freeHead.Insert(link); // insert into free list
  }
  int32 Count(void) {
    int n = 0;
    CLink<T> *lnk;
    for (lnk = head.next; lnk != &tail; lnk = lnk->next)
      n++;
    return n;
  }
};

#endif // __GTA_TEMPLATES_H__
