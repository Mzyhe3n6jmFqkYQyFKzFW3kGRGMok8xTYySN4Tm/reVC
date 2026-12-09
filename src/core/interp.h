#ifndef __INTERP_H__
#define __INTERP_H__

#include "common.h"

class CEntity;

// The simulation runs in fixed 1/30 s ticks while rendering is uncapped. To
// keep the picture smooth the transforms that were produced by the last two
// ticks are blended at render time. The blended pose is written into the
// simulation matrix because the shadow pass and the skinned meshes read it,
// and the real pose is put back before the next tick.
void InterpSnapshotPrev(void); // before a tick: remember the previous pose
void InterpSnapshotCur(void);  // after a tick: remember the new pose
void InterpApplyRender(void);  // before rendering: blend the two poses

// [Interp] in revc.toml, read by LoadINISettings like the rest of the engine's
// settings and written back by SaveINISettings, and shown on the Graphics page.
namespace Interp {
extern int8 Bones; // 0 draws the last tick's pose as it is, without blending
extern float Cull; // metres from the camera; 0 blends everything
}

// What the last render blend did: the entity matrices that were blended, the
// pose slots that were held, and the bone matrices that were interpolated. A
// run that reads these can tell that the blending is on instead of assuming
// it: they are all zero when it is not.
void InterpDebugCounts(int *entities, int *slots, int *slotCapacity, int *bones);

// Where the player's own body and car ended up in the pose pool: the slot each
// holds (-1 for none) and how many other poses were claimed before it in list
// order, which is the order the pool used to be handed out in. With a full pool
// the order number alone says whether the old rule would have dropped them.
struct InterpPlayerSlots {
  int pedSlot, vehicleSlot;
  int pedOrder, vehicleOrder;
};
void InterpDebugPlayerSlots(InterpPlayerSlots *out);

// The two tick matrices recorded for an entity, and the orientation the blend
// would draw at `t` (the three basis vectors the matrix stores). This is what
// the test bridge's "interp steps" samples inside one tick to measure the
// angular step of a rotation; the game itself does not call any of it.
bool InterpGetTickPair(const CEntity *entity, CMatrix &prev, CMatrix &cur);
bool InterpSampleBasis(const CEntity *entity, float t, CVector &right,
                       CVector &forward, CVector &up);
bool InterpGetCameraPair(CMatrix &prev, CMatrix &cur);
bool InterpSampleCameraBasis(float t, CVector &right, CVector &forward,
                             CVector &up);

#endif
