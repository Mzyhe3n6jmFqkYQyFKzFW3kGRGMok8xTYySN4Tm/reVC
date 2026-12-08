#ifndef __GTA_TEMPLATES_H__
#define __GTA_TEMPLATES_H__

#include <new>

#include "Pool.h"

// A store of model infos. The ceiling comes from [Limits]; the entries are
// reserved as address space and constructed in chunks as the game needs them,
// so a bigger ceiling costs nothing until it is used. Addresses stay stable
// (the model info pointers are handed out), which is why this does not realloc.
template <typename T, int32 defaultSize> class CStore {
public:
  int32 allocPtr;
  int32 capacity;
  int32 made;
  int32 committed; // bytes of `store` committed, always page aligned
  T *store;

  CStore(void) : allocPtr(0), capacity(0), made(0), committed(0), store(nil) {}

  // Commits whole pages up to `want` entries. The pages are what the budget is
  // charged for, so the watermark is kept page aligned and a Clear can hand
  // exactly those pages back.
  bool CommitTo(int32 want) {
    size_t need = (size_t)want * sizeof(T);
    size_t to = (need + 4095) & ~(size_t)4095;
    if ((int32)to <= committed)
      return true;
    if (!PoolCommit(store, (size_t)committed, to - (size_t)committed))
      return false;
    committed = (int32)to;
    return true;
  }

  void GrowTo(int32 want) {
    if (want <= made)
      return;
    int32 next = made + 256;
    if (next < want)
      next = want;
    if (next > capacity)
      next = capacity;
    if (!CommitTo(next))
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

  // Entry slots up to `keep` are what stays: everything above them was shut
  // down by its owner before the game re-initialised the store (a level or a
  // mod reload), so the pages holding only those entries go back to the budget
  // instead of staying committed for the rest of the run.
  void ReleaseAbove(int32 keep) {
    if (!store || committed <= 0)
      return;
    size_t from = ((size_t)keep * sizeof(T) + 4095) & ~(size_t)4095;
    if (from >= (size_t)committed)
      return;
    if (!PoolDecommit(store, from, (size_t)committed - from))
      return;
    committed = (int32)from;
    if (made > keep)
      made = keep;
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
  void Clear(void) {
    ReleaseAbove(defaultSize < made ? defaultSize : made);
    allocPtr = 0;
  }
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
