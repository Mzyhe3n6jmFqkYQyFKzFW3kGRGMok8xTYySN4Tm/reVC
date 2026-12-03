#ifndef __INTERP_H__
#define __INTERP_H__

// The simulation runs in fixed 1/30 s ticks while rendering is uncapped. To
// keep the picture smooth the transforms that were produced by the last two
// ticks are blended at render time.
void InterpSnapshotPrev(void);
void InterpApplyRender(void);

#endif
