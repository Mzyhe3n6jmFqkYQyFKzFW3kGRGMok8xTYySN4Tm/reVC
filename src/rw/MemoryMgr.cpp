#include "common.h"
#include <new>
#include "MemoryHeap.h"
#include "MemoryMgr.h"

#ifdef _WIN32
#include <malloc.h>	// _msize
#endif

// Reported by PoolHeap.cpp, the same counter librw's own accounting uses.
extern "C" void PoolBudgetAccountRw(long long delta);

// Everything librw and the game allocate through this file is counted against
// the engine's memory budget: these functions are what the RenderWare memory
// functions point at, and RwMallocAlign goes through them as well. The size is
// the one the CRT actually handed out, so freeing subtracts what was added.
static void
AccountAllocated(void *mem)
{
#ifdef _WIN32
	if(mem != nil)
		PoolBudgetAccountRw((long long)_msize(mem));
#endif
}

static void
AccountFreed(void *mem)
{
#ifdef _WIN32
	if(mem != nil)
		PoolBudgetAccountRw(-(long long)_msize(mem));
#endif
}


uint8 *pMemoryTop;

extern uint8 _end[];
extern uint8 _stack_size[];

void
InitMemoryMgr(void)
{
#ifdef USE_CUSTOM_ALLOCATOR
#ifdef GTA_PS2
	// not quite clear what the 0x1000s and 0x10 are exactly
	uint32 memUsed = (uint32)_end + (uint32)_stack_size + 0x1000 + 0x1000;
	uint32 heapSize = 32*1024*1024 - memUsed - 0x10;
printf("Heap size: %d\n", heapSize);
	gMainHeap.Init(heapSize);

#else
	// randomly allocate 128mb
	gMainHeap.Init(128*1024*1024);
#endif
#endif
}


RwMemoryFunctions memFuncs = {
	MemoryMgrMalloc,
	MemoryMgrFree,
	MemoryMgrRealloc,
	MemoryMgrCalloc
};

// game seems to be using heap directly here, but this is nicer
// (and with the custom allocator off, it is how the game's own C++ allocations
// get onto the heap the memory budget counts)
void *operator new(size_t sz) { void *p = MemoryMgrMalloc(sz ? sz : 1); if(p == nil) throw std::bad_alloc(); return p; }
void *operator new[](size_t sz) { void *p = MemoryMgrMalloc(sz ? sz : 1); if(p == nil) throw std::bad_alloc(); return p; }
void operator delete(void *ptr) throw() { MemoryMgrFree(ptr); }
void operator delete[](void *ptr) throw() { MemoryMgrFree(ptr); }
void operator delete(void *ptr, size_t) throw() { MemoryMgrFree(ptr); }
void operator delete[](void *ptr, size_t) throw() { MemoryMgrFree(ptr); }

void*
MemoryMgrMalloc(size_t size)
{
#ifdef USE_CUSTOM_ALLOCATOR
	void *mem = gMainHeap.Malloc(size);
#else
	void *mem = malloc(size);
#endif
	AccountAllocated(mem);
	if((uint8*)mem + size > pMemoryTop)
		pMemoryTop = (uint8*)mem + size ;
	return mem;
}

void*
MemoryMgrRealloc(void *ptr, size_t size)
{
	void *mem;
#ifdef USE_CUSTOM_ALLOCATOR
	mem = gMainHeap.Realloc(ptr, size);
#else
#ifdef _WIN32
	if(ptr == nil){
		mem = realloc(ptr, size);
		AccountAllocated(mem);
	}else if(size == 0){
		AccountFreed(ptr);
		mem = realloc(ptr, size);
	}else{
		size_t old = _msize(ptr);
		mem = realloc(ptr, size);
		if(mem != nil)
			PoolBudgetAccountRw((long long)_msize(mem) - (long long)old);
	}
#else
	mem = realloc(ptr, size);
#endif
#endif
	if((uint8*)mem + size  > pMemoryTop)
		pMemoryTop = (uint8*)mem + size ;
	return mem;
}

void*
MemoryMgrCalloc(size_t num, size_t size)
{
#ifdef USE_CUSTOM_ALLOCATOR
	void *mem = gMainHeap.Malloc(num*size);
#else
	void *mem = calloc(num, size);
#endif
	AccountAllocated(mem);
	if((uint8*)mem + size  > pMemoryTop)
		pMemoryTop = (uint8*)mem + size ;
#ifdef FIX_BUGS
	memset(mem, 0, num*size);
#endif
	return mem;
}

void
MemoryMgrFree(void *ptr)
{
#ifdef USE_CUSTOM_ALLOCATOR
#ifdef FIX_BUGS
	// i don't suppose this is handled by RW?
	if(ptr == nil) return;
#endif
	gMainHeap.Free(ptr);
#else
	AccountFreed(ptr);
	free(ptr);
#endif
}

void *
RwMallocAlign(RwUInt32 size, RwUInt32 align)
{
#if defined (FIX_BUGS) || defined(FIX_BUGS_64)
	uintptr ptralign = align-1;
	void *mem = (void *)MemoryMgrMalloc(size + sizeof(uintptr) + ptralign);

	ASSERT(mem != nil);

	void *addr = (void *)((((uintptr)mem) + sizeof(uintptr) + ptralign) & ~ptralign);

	ASSERT(addr != nil);
#else
	void *mem = (void *)MemoryMgrMalloc(size + align);

	ASSERT(mem != nil);

	void *addr = (void *)((((uintptr)mem) + align) & ~(align - 1));

	ASSERT(addr != nil);
#endif

	*(((void **)addr) - 1) = mem;

	return addr;
}

void
RwFreeAlign(void *mem)
{
	ASSERT(mem != nil);

	void *addr = *(((void **)mem) - 1);

	ASSERT(addr != nil);

	MemoryMgrFree(addr);
}
