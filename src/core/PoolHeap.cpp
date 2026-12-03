#include "common.h"

// Pool storage helpers declared in templates.h. They live in their own
// translation unit so windows.h (and its GetObject/min/max macros) never
// reaches the headers that define and use CPool.

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>

void *PoolReserve(size_t bytes)
{
	return VirtualAlloc(0, bytes, MEM_RESERVE, PAGE_READWRITE);
}

void PoolCommit(void *base, size_t offset, size_t bytes)
{
	if (bytes)
		VirtualAlloc((uint8*)base + offset, bytes, MEM_COMMIT, PAGE_READWRITE);
}

void PoolRelease(void *base, bool reserved)
{
	(void)reserved;
	if (base)
		VirtualFree(base, 0, MEM_RELEASE);
}

#else

void *PoolReserve(size_t bytes)
{
	return new uint8[bytes];
}

void PoolCommit(void *base, size_t offset, size_t bytes)
{
	(void)base; (void)offset; (void)bytes;
}

void PoolRelease(void *base, bool reserved)
{
	(void)reserved;
	delete[] (uint8*)base;
}

#endif
