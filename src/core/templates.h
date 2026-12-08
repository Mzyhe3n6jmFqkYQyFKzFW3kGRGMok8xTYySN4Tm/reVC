#ifndef __GTA_TEMPLATES_H__
#define __GTA_TEMPLATES_H__

#include <new>

#include "Pool.h"
#include "PoolArray.h"

// A store of model infos. The ceiling comes from [Limits]; the entries are
// reserved as address space and constructed in chunks as the game needs them,
// so a bigger ceiling costs nothing until it is used. Addresses stay stable
// (the model info pointers are handed out), which is why this does not realloc.
// It is a CPoolArray with a bump allocator on top: the same reserved pages, the
// same budget, the same way of giving a removed mod's entries back.
template <typename T, int32 defaultSize> class CStore {
  static constexpr int32 CHUNK = 256;

public:
  CPoolArray<T> store;
  int32 allocPtr = 0;

  // What a Clear keeps: the entries the game had before a mod added its own.
  int32 GetKept(void) const {
    return defaultSize < store.GetCommitted() ? defaultSize
                                              : store.GetCommitted();
  }

  void GrowTo(int32 want) {
    const int32 made = store.GetCommitted();
    if (want <= made)
      return;
    if (!store.Ensure(want))
      return;
    for (int32 i = made; i < store.GetCommitted(); i++)
      new (&store[i]) T();
  }

  void Configure(int32 ceiling) {
    if (store.GetBase() != nil)
      return;
    if (ceiling < defaultSize)
      ceiling = defaultSize;
    if (!store.Reserve(ceiling, CHUNK))
      return;
    GrowTo(defaultSize);
  }

  T *Alloc(void) {
    if (store.GetBase() == nil)
      Configure(defaultSize);
    const int32 capacity = store.GetCapacity();
    if (allocPtr >= capacity) {
      printf("Store is full at %d entries\n", capacity);
      assert(0);
      // never hand out a slot past the end: the caller writes through it
      return &store[capacity - 1];
    }
    GrowTo(allocPtr + 1);
    // the budget may have refused the memory: the store cannot grow
    if (store.GetCommitted() <= allocPtr) {
      printf("Store has no room for another entry (budget)\n");
      return &store[(store.GetCommitted() > 0 ? store.GetCommitted() : 1) - 1];
    }
    return &store[allocPtr++];
  }

  // The entries above the default were shut down by their owner before the game
  // re-initialised the store (a level or a mod reload), so the pages holding
  // only those go back to the budget instead of staying committed.
  void Clear(void) {
    store.ReleaseAbove(GetKept());
    allocPtr = 0;
  }

  int32 GetIndex(T *item) {
    assert(item >= store.GetBase());
    assert(item < store.GetBase() + store.GetCapacity());
    return (int32)(item - store.GetBase());
  }
  int32 GetCapacity(void) const { return store.GetCapacity(); }
  T *GetItem(int32 index) {
    assert(index >= 0);
    assert(index < store.GetCommitted());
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
