#ifndef __AUDIO_MEMORY_H__
#define __AUDIO_MEMORY_H__

#include <stdlib.h>
#ifdef _WIN32
#include <malloc.h> // _msize
#endif

// The sample banks and the decode buffers of the streams are as much memory as
// the RenderWare heap, but they never go through it. They are counted on their
// own budget line here; the size comes from the allocator, so a free gives back
// exactly what the allocation added and realloc only moves the difference.
extern "C" void PoolBudgetAccountAudio(long long delta);

static inline void *AudioMalloc(size_t size) {
  void *p = malloc(size);
#ifdef _WIN32
  if (p != nil)
    PoolBudgetAccountAudio((long long)_msize(p));
#endif
  return p;
}

static inline void *AudioRealloc(void *p, size_t size) {
#ifdef _WIN32
  if (p == nil)
    return AudioMalloc(size);
  size_t old = _msize(p);
  void *q = realloc(p, size);
  if (q != nil)
    PoolBudgetAccountAudio((long long)_msize(q) - (long long)old);
  return q;
#else
  return realloc(p, size);
#endif
}

static inline void AudioFree(void *p) {
#ifdef _WIN32
  if (p != nil)
    PoolBudgetAccountAudio(-(long long)_msize(p));
#endif
  free(p);
}

#endif // __AUDIO_MEMORY_H__
