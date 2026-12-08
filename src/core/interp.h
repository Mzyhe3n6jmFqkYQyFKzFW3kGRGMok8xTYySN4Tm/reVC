#ifndef __INTERP_H__
#define __INTERP_H__

// The simulation runs in fixed 1/30 s ticks while rendering is uncapped. To
// keep the picture smooth the transforms that were produced by the last two
// ticks are blended at render time. The blended pose is written into the
// simulation matrix because the shadow pass and the skinned meshes read it,
// and the real pose is put back before the next tick.
void InterpSnapshotPrev(void); // before a tick: remember the previous pose
void InterpSnapshotCur(void);  // after a tick: remember the new pose
void InterpApplyRender(void);  // before rendering: blend the two poses

#endif
