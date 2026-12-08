#include "common.h"

#include "Pools.h"
#include "Treadable.h"
#include "rpworld.h"

void *CTreadable::operator new(size_t sz) throw() {
  return CPools::GetTreadablePool()->New();
}
void CTreadable::operator delete(void *p, size_t sz) throw() {
  CPools::GetTreadablePool()->Delete((CTreadable *)p);
}
