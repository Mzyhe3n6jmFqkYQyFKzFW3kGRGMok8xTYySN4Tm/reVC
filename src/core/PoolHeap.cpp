#include "common.h"

// Pool storage helpers declared in templates.h. They live in their own
// translation unit so windows.h (and its GetObject/min/max macros) never
// reaches the headers that define and use CPool.

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>

static size_t s_budgetTotal;	// 0 = no budget
static size_t s_budgetUsed;

void PoolBudgetSetTotal(size_t bytes)
{
	s_budgetTotal = bytes;
}

size_t PoolBudgetTotal(void) { return s_budgetTotal; }
size_t PoolBudgetUsed(void) { return s_budgetUsed; }

bool PoolCommit(void *base, size_t offset, size_t bytes)
{
	if (bytes == 0)
		return true;
	if (s_budgetTotal && s_budgetUsed + bytes > s_budgetTotal){
		debug("memory budget: %u of %u MB used, %u KB refused\n",
		      (uint32)(s_budgetUsed / (1024*1024)), (uint32)(s_budgetTotal / (1024*1024)),
		      (uint32)(bytes / 1024));
		return false;
	}
	if (!VirtualAlloc((uint8*)base + offset, bytes, MEM_COMMIT, PAGE_READWRITE))
		return false;
	s_budgetUsed += bytes;
	return true;
}

void *PoolReserve(size_t bytes)
{
	return VirtualAlloc(0, bytes, MEM_RESERVE, PAGE_READWRITE);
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

bool PoolCommit(void *base, size_t offset, size_t bytes)
{
	(void)base; (void)offset; (void)bytes;
	return true;
}

void PoolRelease(void *base, bool reserved)
{
	(void)reserved;
	delete[] (uint8*)base;
}

#endif
