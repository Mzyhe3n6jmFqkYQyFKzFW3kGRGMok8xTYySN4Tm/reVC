#include "common.h"
#include "interp.h"
#include "Camera.h"
#include "Entity.h"
#include "Ped.h"
#include "Physical.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Quaternion.h"
#include "RpAnimBlend.h"
#include "RwHelper.h"
#include "Timer.h"
#include "Vehicle.h"
#include "World.h"

// [Interp] in revc.toml, read by LoadINISettings the way the rest of the
// engine's settings are read and written back by SaveINISettings.
namespace Interp {
int8 Bones = 1;
float Cull = 0.0f;
}

// The animation of a skinned model is posed once per logic tick, so at 240 fps
// a ped moves in 30 Hz steps while everything around it is interpolated. The
// two poses around the current frame are kept here and blended before drawing,
// the same way the entity matrices are.
//
// Only the peds the game animates every tick are kept: the pose has to be the
// tick's own, and an entity that stops being updated would keep a blended pose
// for ever.
#define MAX_BONE_SLOTS 48

struct BoneSlot
{
	CEntity *entity;
	RpHAnimHierarchy *hier;
	int nodes;
	RwMatrix *prev;
	RwMatrix *cur;
	bool used;
	// the player's own body and the car he is sitting in: their slot is not
	// handed to anyone else while it holds them, whatever the crowd does
	bool reserved;
};

static BoneSlot s_boneSlots[MAX_BONE_SLOTS];

static CMatrix s_prevCamera;
static bool s_hasPrevCamera;

static int s_blendedEntities;
static int s_usedBoneSlots;
static int s_blendedBones;
static int s_pedListOrder;
static int s_vehicleListOrder;

// --- the rotation between two ticks -----------------------------------------
//
// Blending a rotation by lerping its basis vectors and normalising the result
// (nlerp) does not travel the arc between two orientations at a constant rate:
// the middle of the arc moves faster than its ends, and at a big angle the lerp
// collapses towards the origin, where normalising it can even flip the pose. A
// quaternion slerp walks the arc itself at a constant angular rate, so the
// rotation of a tick is divided evenly over the frames that draw it.
//
// The quaternions are built from the *columns* of the rotation, i.e. from the
// images of the three local axes: the engine's CMatrix keeps those as (right,
// forward, up) and an RwMatrix keeps them as (right, up, at), and in either
// order the three are a proper rotation, determinant +1. Only the camera's
// triad is not one, and it says why where it uses this.

// The rotation an orthonormal basis describes, as a quaternion. Shepperd's
// method takes the largest of the four components out of the trace, so no pose
// - not even a half turn - is divided by something close to zero.
static void
BasisToQuat(const CVector &x, const CVector &y, const CVector &z, CQuaternion &q)
{
	float trace = x.x + y.y + z.z;

	if (trace > 0.0f) {
		float s = Sqrt(trace + 1.0f) * 2.0f; // 4w
		q.w = 0.25f * s;
		q.x = (y.z - z.y) / s;
		q.y = (z.x - x.z) / s;
		q.z = (x.y - y.x) / s;
	} else if (x.x > y.y && x.x > z.z) {
		float s = Sqrt(1.0f + x.x - y.y - z.z) * 2.0f; // 4qx
		q.x = 0.25f * s;
		q.w = (y.z - z.y) / s;
		q.y = (x.y + y.x) / s;
		q.z = (z.x + x.z) / s;
	} else if (y.y > z.z) {
		float s = Sqrt(1.0f + y.y - x.x - z.z) * 2.0f; // 4qy
		q.y = 0.25f * s;
		q.w = (z.x - x.z) / s;
		q.x = (x.y + y.x) / s;
		q.z = (y.z + z.y) / s;
	} else {
		float s = Sqrt(1.0f + z.z - x.x - y.y) * 2.0f; // 4qz
		q.z = 0.25f * s;
		q.w = (x.y - y.x) / s;
		q.x = (z.x + x.z) / s;
		q.y = (y.z + z.y) / s;
	}
}

// The basis a rotation describes, in the same convention BasisToQuat reads.
static void
QuatToBasis(const CQuaternion &q, CVector &x, CVector &y, CVector &z)
{
	float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
	float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
	float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;

	x = CVector(1.0f - 2.0f * (yy + zz), 2.0f * (xy + wz), 2.0f * (xz - wy));
	y = CVector(2.0f * (xy - wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz + wx));
	z = CVector(2.0f * (xz + wy), 2.0f * (yz - wx), 1.0f - 2.0f * (xx + yy));
}

// The shortest arc between two rotations. `q2` is taken by value: q and -q are
// the same rotation, so the nearer of the two is the one on the short arc.
static bool
SlerpQuat(const CQuaternion &q1, CQuaternion q2, float t, CQuaternion &out)
{
	float dot = DotProduct(q1, q2);

	if (dot < 0.0f) {
		q2 = -q2;
		dot = -dot;
	}

	// Two poses a half turn apart have no short arc to travel: they are
	// perpendicular in quaternion space. The lerp collapsed right in the middle
	// of that turn and the next tick snapped, so the caller snaps here too
	// instead of spinning through an axis that is only there because of
	// rounding.
	if (dot < 0.0017f)
		return false;

	if (dot > 0.999999f) {
		// the same orientation twice: there is no arc to divide, and the sine
		// below would be the difference of two nearly equal numbers
		out = q1 * (1.0f - t) + q2 * t;
		out.Normalise();
		return true;
	}

	float theta = Acos(dot);
	float invSin = 1.0f / Sin(theta);

	out = q1 * (Sin((1.0f - t) * theta) * invSin) +
	      q2 * (Sin(t * theta) * invSin);
	out.Normalise();
	return true;
}

// Whether the vector can be one axis of a rotation. A scaled bone or a pose
// that collapsed fails this, and the caller keeps its own fallback: there is no
// arc to travel along a basis that is not a rotation.
static bool
UnitLength(const CVector &v)
{
	float sq = v.MagnitudeSqr();
	return sq > 0.998f && sq < 1.002f;
}

// Blends two rotations with a slerp. Both triples have to be unit-length
// orthonormal sets of the handedness the quaternion convention expects (the
// caller corrects the camera's, see BlendCameraMatrix); false means there was
// no arc and the caller has to decide what to draw.
static bool
SlerpBasis(const CVector &fromX, const CVector &fromY, const CVector &fromZ,
           const CVector &toX, const CVector &toY, const CVector &toZ, float t,
           CVector &outX, CVector &outY, CVector &outZ)
{
	if (!UnitLength(fromX) || !UnitLength(fromY) || !UnitLength(fromZ) ||
	    !UnitLength(toX) || !UnitLength(toY) || !UnitLength(toZ))
		return false;

	CQuaternion q1, q2, q;
	BasisToQuat(fromX, fromY, fromZ, q1);
	BasisToQuat(toX, toY, toZ, q2);
	if (!SlerpQuat(q1, q2, t, q))
		return false;

	QuatToBasis(q, outX, outY, outZ);
	return true;
}

static void
BlendCameraMatrix(const CMatrix &from, const CMatrix &to, float t, CMatrix &out)
{
	// The camera stores its left vector rather than right, so its triad
	// (left, forward, up) has determinant -1: it is the mirror image of a
	// rotation and cannot be read as a quaternion as it stands. Negating the
	// first vector makes it a rotation, and negating it back afterwards is what
	// keeps the camera's own handedness - blending the triad just as it is
	// stored would mirror the picture.
	CVector pos = from.GetPosition() + (to.GetPosition() - from.GetPosition()) * t;
	CVector left, fwd, up;

	if (!SlerpBasis(-from.GetRight(), from.GetForward(), from.GetUp(),
	                -to.GetRight(), to.GetForward(), to.GetUp(), t, left, fwd,
	                up)) {
		// a collapsed or reversed pair of ticks has no arc: snap to the new
		// pose instead of normalising something close to zero
		out.CopyOnlyMatrix(to);
		out.GetPosition() = pos;
		return;
	}

	out.GetRight() = -left;
	out.GetForward() = fwd;
	out.GetUp() = up;
	out.GetPosition() = pos;
}

static void
BlendEntityMatrix(const CMatrix &from, const CMatrix &to, float t, CMatrix &out)
{
	// entities store (right, forward, up) with up = right x forward, and that
	// order is the rotation itself, so rebuilding the basis in the same order
	// keeps its handedness. Building it the camera way mirrors the model, which
	// made car doors open on the wrong side.
	CVector pos = from.GetPosition() + (to.GetPosition() - from.GetPosition()) * t;
	CVector right, fwd, up;

	if (!SlerpBasis(from.GetRight(), from.GetForward(), from.GetUp(),
	                to.GetRight(), to.GetForward(), to.GetUp(), t, right, fwd,
	                up)) {
		// a reversed pair of ticks made the lerp collapse towards zero, and a
		// collapsed basis cannot be drawn: snap to the new pose instead
		out.CopyOnlyMatrix(to);
		out.GetPosition() = pos;
		return;
	}

	out.GetRight() = right;
	out.GetForward() = fwd;
	out.GetUp() = up;
	out.GetPosition() = pos;
}

// Whether an entity is close enough to the camera to be worth interpolating.
// [Interp] Cull = 0 blends everything; a positive number only blends what is
// inside that many metres. The player's own body and the car he is sitting in
// are always blended: they are what the frame is looked at through.
static bool
ShouldBlend(CEntity *ent)
{
	if (Interp::Cull <= 0.0f)
		return true;
	if (ent == FindPlayerPed() || ent == FindPlayerVehicle())
		return true;
	return (ent->GetPosition() - TheCamera.GetMatrix().GetPosition())
	           .MagnitudeSqr() <= SQR(Interp::Cull);
}

static void
FreeBoneSlot(BoneSlot *slot)
{
	// the entity can outlive the slot (a slot is reused for another ped), so
	// the reference has to be taken back or the old entity would nil the new
	// owner's pointer the day it is deleted
	if (slot->entity != nil)
		slot->entity->CleanUpOldReference((CEntity **)&slot->entity);
	free(slot->prev);
	free(slot->cur);
	memset(slot, 0, sizeof(*slot));
}

// One matrix per node, twice. A slot that keeps its node count keeps its
// buffers, so a steady crowd does not touch the heap.
static bool
ResizeBoneSlot(BoneSlot *slot, int nodes)
{
	RwMatrix *prev = (RwMatrix*)malloc(sizeof(RwMatrix) * nodes);
	RwMatrix *cur = (RwMatrix*)malloc(sizeof(RwMatrix) * nodes);
	if (prev == nil || cur == nil) {
		free(prev);
		free(cur);
		return false;
	}
	free(slot->prev);
	free(slot->cur);
	slot->prev = prev;
	slot->cur = cur;
	slot->nodes = nodes;
	return true;
}

static BoneSlot *
FindBoneSlot(const CEntity *ent)
{
	if (ent == nil)
		return nil;
	for (int i = 0; i < MAX_BONE_SLOTS; i++)
		if (s_boneSlots[i].entity == ent)
			return &s_boneSlots[i];
	return nil;
}

// The slot a pose may take: an idle one, and for the player's own body also one
// that belongs to somebody else, because with a crowd the pool is otherwise
// full of the peds around him. A reserved slot is never given away this way.
static BoneSlot *
TakeBoneSlot(bool reserved)
{
	for (int i = 0; i < MAX_BONE_SLOTS; i++)
		if (s_boneSlots[i].entity == nil)
			return &s_boneSlots[i];
	if (!reserved)
		return nil;
	for (int i = 0; i < MAX_BONE_SLOTS; i++)
		if (!s_boneSlots[i].reserved)
			return &s_boneSlots[i];
	return nil;
}

// Whether the entity is one the game animates every tick and draws, i.e. one
// whose pose is worth keeping.
static bool
CanBlendPose(CEntity *ent)
{
	if (ent == nil || ent->m_rwObject == nil ||
	    RwObjectGetType(ent->m_rwObject) != rpCLUMP)
		return false;
	RpClump *clump = ent->GetClump();
	if (clump == nil || !IsClumpSkinned(clump))
		return false;
	// only what the game animates every tick, and only what is drawn
	if (ent->bOffscreen || RpAnimBlendClumpGetFirstAssociation(clump) == nil)
		return false;
	return GetAnimHierarchyFromSkinClump(clump) != nil;
}

// One entity's pose slot, refreshed with the pose of this tick. Returns whether
// the entity competes for the pool at all, which is what the bridge's report
// counts the player's own place in that order with.
static bool
ClaimBoneSlot(CEntity *ent, bool reserved)
{
	if (!CanBlendPose(ent))
		return false;
	RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(ent->GetClump());
	if (hier == nil || hier->numNodes <= 0)
		return false;

	BoneSlot *slot = FindBoneSlot(ent);
	bool fresh = false;
	if (slot == nil) {
		slot = TakeBoneSlot(reserved);
		if (slot == nil)
			return true;	// the pool is for what is in front of the player
		FreeBoneSlot(slot);
	}
	if (slot->nodes != hier->numNodes) {
		if (!ResizeBoneSlot(slot, hier->numNodes)) {
			FreeBoneSlot(slot);
			return true;
		}
		fresh = true;
	}

	RwMatrix *live = RpHAnimHierarchyGetMatrixArray(hier);
	if (fresh) {
		// nothing was recorded for this slot: both ends are this tick's pose
		memcpy(slot->prev, live, sizeof(RwMatrix) * slot->nodes);
	} else {
		// this tick's pose becomes "cur", and the one before it becomes "prev"
		memcpy(slot->prev, slot->cur, sizeof(RwMatrix) * slot->nodes);
	}
	memcpy(slot->cur, live, sizeof(RwMatrix) * slot->nodes);

	// The entity can be deleted between the tick that recorded this pose and
	// the frame that draws it - a mission cleanup, a script, a pool eviction -
	// and the hierarchy lives inside it. Registering the pointer makes the
	// engine nil it on deletion, so the blend below skips the slot instead of
	// reading a freed clump.
	if (slot->entity != ent) {
		if (slot->entity != nil)
			slot->entity->CleanUpOldReference((CEntity **)&slot->entity);
		ent->RegisterReference((CEntity **)&slot->entity);
	}
	slot->entity = ent;
	slot->hier = hier;
	slot->reserved = reserved;
	slot->used = true;
	return true;
}

void
InterpSnapshotPrev(void)
{
	s_prevCamera.CopyOnlyMatrix(TheCamera.GetMatrix());
	s_hasPrevCamera = true;

	CPtrList &list = CWorld::GetMovingEntityList();
	for (CPtrNode *node = list.first; node; node = node->next) {
		CPhysical *phys = (CPhysical*)node->item;
		if (!phys)
			continue;

		// the last render frame left the interpolated pose in the matrix; the
		// tick has to start from the simulated one or every frame adds drift
		if (phys->m_renderBlended) {
			phys->GetMatrix() = phys->m_curMatrix;
			phys->m_renderBlended = false;
		}

		phys->m_prevMatrix.CopyOnlyMatrix(phys->GetMatrix());
		phys->m_prevMatrixValid = true;
	}
}

void
InterpSnapshotCur(void)
{
	CPtrList &list = CWorld::GetMovingEntityList();
	for (CPtrNode *node = list.first; node; node = node->next) {
		CPhysical *phys = (CPhysical*)node->item;
		if (!phys)
			continue;

		phys->m_curMatrix.CopyOnlyMatrix(phys->GetMatrix());
		phys->m_hasCurMatrix = true;
	}

	// The animation poses, after the tick that posed them.
	if (!Interp::Bones) {
		// the pose blending is off: nothing keeps a slot, so turning it back on
		// starts from that tick's pose instead of a stale one
		for (int i = 0; i < MAX_BONE_SLOTS; i++)
			if (s_boneSlots[i].entity != nil)
				FreeBoneSlot(&s_boneSlots[i]);
		return;
	}

	for (int i = 0; i < MAX_BONE_SLOTS; i++)
		s_boneSlots[i].used = false;

	// The player's own body, and the car he is sitting in, hold a slot before
	// anyone else asks for one: the crowd fills the pool in list order, and the
	// entity the player is looking at is the last one that may go back to 30 Hz
	// stepping.
	CPlayerPed *playerPed = FindPlayerPed();
	CVehicle *playerVehicle = FindPlayerVehicle();
	ClaimBoneSlot(playerPed, true);
	ClaimBoneSlot(playerVehicle, true);

	// The order the player's own body and car would have been reached in if the
	// pool were still handed out as the list comes: every qualifying pose in
	// front of them is one that took a slot first. It is only counted for the
	// bridge's report, which is what tells a full pool from a comfortable one.
	s_pedListOrder = -1;
	s_vehicleListOrder = -1;
	int order = 0;
	for (CPtrNode *node = list.first; node; node = node->next) {
		CPhysical *phys = (CPhysical*)node->item;
		if (phys == nil)
			continue;
		if (phys == playerPed) {
			s_pedListOrder = order;
			continue;
		}
		if (phys == playerVehicle) {
			s_vehicleListOrder = order;
			continue;
		}
		if (ClaimBoneSlot(phys, false))
			order++;
	}

	// a ped that stopped being drawn or animated gives its slot back
	for (int i = 0; i < MAX_BONE_SLOTS; i++) {
		BoneSlot *slot = &s_boneSlots[i];
		if (slot->entity == nil || slot->used)
			continue;
		FreeBoneSlot(slot);
	}
}

// Blends the two poses into the matrices the skin is drawn from. The next tick
// recomputes them from the animation, so nothing here reaches the simulation.
static void
BlendSkeletonPoses(float t)
{
	s_usedBoneSlots = 0;
	s_blendedBones = 0;

	for (int i = 0; i < MAX_BONE_SLOTS; i++) {
		BoneSlot *slot = &s_boneSlots[i];
		if (slot->entity == nil || !slot->used)
			continue;
		s_usedBoneSlots++;
		if (!ShouldBlend(slot->entity))
			continue;

		RwMatrix *live = RpHAnimHierarchyGetMatrixArray(slot->hier);
		for (int n = 0; n < slot->nodes; n++) {
			RwMatrix &out = live[n];
			const RwMatrix &from = slot->prev[n];
			const RwMatrix &to = slot->cur[n];
			CVector right, up, at;

			out.pos = from.pos + (to.pos - from.pos) * t;
			if (SlerpBasis(CVector(from.right), CVector(from.up),
			               CVector(from.at), CVector(to.right),
			               CVector(to.up), CVector(to.at), t, right, up, at)) {
				out.right = right;
				out.up = up;
				out.at = at;
			} else {
				// a node that is not a pure rotation (a scaled bone, a pose
				// that collapsed) keeps the plain lerp, which is the only one
				// that can carry a scale along
				out.right = from.right + (to.right - from.right) * t;
				out.up = from.up + (to.up - from.up) * t;
				out.at = from.at + (to.at - from.at) * t;
			}
			out.flags = 0;
			s_blendedBones++;
		}
	}
}

void
InterpApplyRender(void)
{
	if (!s_hasPrevCamera)
		return;

	// No "t near the ends, skip" shortcut: rendering the raw matrix at t=0 and
	// then the blend one frame later made every entity jump one whole tick
	// backwards at the tick boundary, which reads as ghosting. At t=0 the
	// blended pose is the previous tick, and that is what keeps the motion
	// continuous.
	float t = CTimer::GetLogicFraction();

	s_blendedEntities = 0;

	if (TheCamera.m_pRwCamera) {
		CMatrix m;

		if ((TheCamera.GetMatrix().GetPosition() - s_prevCamera.GetPosition()).MagnitudeSqr() > SQR(200.0f)) {
			// teleported: do not fly the camera across the map
			m.CopyOnlyMatrix(TheCamera.GetMatrix());
		} else {
			BlendCameraMatrix(s_prevCamera, TheCamera.GetMatrix(), t, m);
		}

		RwFrame *frame = RwCameraGetFrame(TheCamera.m_pRwCamera);
		RwMatrix *rwm = RwFrameGetMatrix(frame);
		rwm->right = m.GetRight();
		rwm->up = m.GetUp();
		rwm->at = m.GetForward();
		rwm->pos = m.GetPosition();
		RwMatrixUpdate(rwm);
		RwFrameUpdateObjects(frame);
	}

	// Entities are blended in the simulation matrix itself, not just in the
	// render frame, because the shadow pass and the skinned meshes read the
	// same matrix. It is restored at the start of the next tick, so the
	// simulation never sees the interpolated pose.
	CPtrList &list = CWorld::GetMovingEntityList();
	for (CPtrNode *node = list.first; node; node = node->next) {
		CPhysical *phys = (CPhysical*)node->item;
		if (!phys || phys->m_rwObject == nil)
			continue;
		if (!phys->m_prevMatrixValid || !phys->m_hasCurMatrix)
			continue;
		if ((phys->m_curMatrix.GetPosition() - phys->m_prevMatrix.GetPosition()).MagnitudeSqr() > SQR(200.0f))
			continue;	// teleported
		if (!ShouldBlend(phys))
			continue;	// past the blend range: the tick's own pose is drawn

		CMatrix m;

		if (phys->IsPed()) {
			// a ped is skinned: its bones are blended separately, in
			// BlendSkeletonPoses, so here only the position moves
			m.CopyOnlyMatrix(phys->m_curMatrix);
			m.GetPosition() = phys->m_prevMatrix.GetPosition() +
				(phys->m_curMatrix.GetPosition() - phys->m_prevMatrix.GetPosition()) * t;
		} else {
			BlendEntityMatrix(phys->m_prevMatrix, phys->m_curMatrix, t, m);
		}

		phys->GetMatrix() = m;
		phys->UpdateRwFrame();
		phys->m_renderBlended = true;
		s_blendedEntities++;
	}

	// and the animation poses, so a ped's limbs move between ticks too
	BlendSkeletonPoses(t);
}

void
InterpDebugCounts(int *entities, int *slots, int *slotCapacity, int *bones)
{
	if (entities)
		*entities = s_blendedEntities;
	if (slots)
		*slots = s_usedBoneSlots;
	if (slotCapacity)
		*slotCapacity = MAX_BONE_SLOTS;
	if (bones)
		*bones = s_blendedBones;
}

void
InterpDebugPlayerSlots(InterpPlayerSlots *out)
{
	if (out == nil)
		return;
	BoneSlot *ped = FindBoneSlot(FindPlayerPed());
	BoneSlot *vehicle = FindBoneSlot(FindPlayerVehicle());
	out->pedSlot = ped ? (int)(ped - s_boneSlots) : -1;
	out->vehicleSlot = vehicle ? (int)(vehicle - s_boneSlots) : -1;
	out->pedOrder = s_pedListOrder;
	out->vehicleOrder = s_vehicleListOrder;
}

bool
InterpGetTickPair(const CEntity *entity, CMatrix &prev, CMatrix &cur)
{
	const CPhysical *phys = (const CPhysical*)entity;
	if (phys == nil || !phys->m_prevMatrixValid || !phys->m_hasCurMatrix)
		return false;
	prev.CopyOnlyMatrix(phys->m_prevMatrix);
	cur.CopyOnlyMatrix(phys->m_curMatrix);
	return true;
}

bool
InterpSampleBasis(const CEntity *entity, float t, CVector &right, CVector &forward,
                  CVector &up)
{
	const CPhysical *phys = (const CPhysical*)entity;
	if (phys == nil || !phys->m_prevMatrixValid || !phys->m_hasCurMatrix)
		return false;
	CMatrix m;
	BlendEntityMatrix(phys->m_prevMatrix, phys->m_curMatrix, t, m);
	right = m.GetRight();
	forward = m.GetForward();
	up = m.GetUp();
	return true;
}

bool
InterpGetCameraPair(CMatrix &prev, CMatrix &cur)
{
	if (!s_hasPrevCamera)
		return false;
	prev.CopyOnlyMatrix(s_prevCamera);
	cur.CopyOnlyMatrix(TheCamera.GetMatrix());
	return true;
}

bool
InterpSampleCameraBasis(float t, CVector &right, CVector &forward, CVector &up)
{
	if (!s_hasPrevCamera)
		return false;
	CMatrix m;
	BlendCameraMatrix(s_prevCamera, TheCamera.GetMatrix(), t, m);
	right = m.GetRight();
	forward = m.GetForward();
	up = m.GetUp();
	return true;
}
