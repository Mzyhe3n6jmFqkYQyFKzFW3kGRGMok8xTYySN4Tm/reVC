#include "common.h"
#include "interp.h"
#include "Camera.h"
#include "Timer.h"
#include "World.h"
#include "Physical.h"
#include "Entity.h"
#include "Ped.h"
#include "RwHelper.h"
#include "RpAnimBlend.h"

// the settings file, read the way the rest of the engine reads it
bool ReadSettingFromFile(const char *file, const char *cat, const char *key, uint32 *out);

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
};

static BoneSlot s_boneSlots[MAX_BONE_SLOTS];
static bool s_boneInterpOn = true;
static bool s_boneInterpRead;

static CMatrix s_prevCamera;
static bool s_hasPrevCamera;

static void
BlendCameraMatrix(const CMatrix &from, const CMatrix &to, float t, CMatrix &out)
{
	// the camera stores its left vector rather than right, so this handedness
	// is deliberate and must stay as it is
	CVector pos = from.GetPosition() + (to.GetPosition() - from.GetPosition()) * t;
	CVector fwd = from.GetForward() + (to.GetForward() - from.GetForward()) * t;
	CVector up = from.GetUp() + (to.GetUp() - from.GetUp()) * t;

	fwd.Normalise();
	up.Normalise();

	CVector right = CrossProduct(up, fwd);
	right.Normalise();
	up = CrossProduct(fwd, right);

	out.GetRight() = right;
	out.GetUp() = up;
	out.GetForward() = fwd;
	out.GetPosition() = pos;
}

static void
BlendEntityMatrix(const CMatrix &from, const CMatrix &to, float t, CMatrix &out)
{
	// entities store (right, forward, up) with up = right x forward. Building
	// the basis this way keeps that handedness; doing it the camera way
	// mirrors the model, which made car doors open on the wrong side.
	CVector pos = from.GetPosition() + (to.GetPosition() - from.GetPosition()) * t;
	CVector fwd = from.GetForward() + (to.GetForward() - from.GetForward()) * t;
	CVector right = from.GetRight() + (to.GetRight() - from.GetRight()) * t;

	// a reversed pair of ticks makes the blended vectors collapse; snap to the
	// new pose instead of normalising something close to zero
	if (fwd.MagnitudeSqr() < 1.0e-6f || right.MagnitudeSqr() < 1.0e-6f) {
		out.CopyOnlyMatrix(to);
		out.GetPosition() = pos;
		return;
	}

	fwd.Normalise();
	right.Normalise();

	CVector up = CrossProduct(right, fwd);
	up.Normalise();
	right = CrossProduct(fwd, up);
	right.Normalise();

	out.GetRight() = right;
	out.GetForward() = fwd;
	out.GetUp() = up;
	out.GetPosition() = pos;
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
	if (!s_boneInterpRead) {
		uint32 on = 1;
		if (ReadSettingFromFile("revc.toml", "Graphics", "AnimationInterp", &on))
			s_boneInterpOn = on != 0;
		s_boneInterpRead = true;
	}
	if (!s_boneInterpOn)
		return;

	for (int i = 0; i < MAX_BONE_SLOTS; i++)
		s_boneSlots[i].used = false;

	for (CPtrNode *node = list.first; node; node = node->next) {
		CPhysical *phys = (CPhysical*)node->item;
		CEntity *ent = phys;
		if (!ent || ent->m_rwObject == nil || RwObjectGetType(ent->m_rwObject) != rpCLUMP)
			continue;
		RpClump *clump = ent->GetClump();
		if (clump == nil || !IsClumpSkinned(clump))
			continue;
		// only what the game animates every tick, and only what is drawn
		if (ent->bOffscreen || RpAnimBlendClumpGetFirstAssociation(clump) == nil)
			continue;
		RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(clump);
		if (hier == nil || hier->numNodes <= 0)
			continue;

		BoneSlot *slot = nil;
		for (int i = 0; i < MAX_BONE_SLOTS; i++)
			if (s_boneSlots[i].entity == ent && s_boneSlots[i].hier == hier &&
			    s_boneSlots[i].nodes == hier->numNodes)
				slot = &s_boneSlots[i];
		if (slot == nil) {
			for (int i = 0; i < MAX_BONE_SLOTS && slot == nil; i++)
				if (s_boneSlots[i].entity == nil)
					slot = &s_boneSlots[i];
			if (slot == nil)
				continue;	// the pool is for what is in front of the player
			slot->entity = ent;
			slot->hier = hier;
			slot->nodes = hier->numNodes;
			slot->prev = (RwMatrix*)malloc(sizeof(RwMatrix) * slot->nodes);
			slot->cur = (RwMatrix*)malloc(sizeof(RwMatrix) * slot->nodes);
			if (slot->prev == nil || slot->cur == nil) {
				free(slot->prev);
				free(slot->cur);
				slot->entity = nil;
				continue;
			}
			RwMatrix *live = RpHAnimHierarchyGetMatrixArray(hier);
			memcpy(slot->prev, live, sizeof(RwMatrix) * slot->nodes);
			memcpy(slot->cur, live, sizeof(RwMatrix) * slot->nodes);
		}

		// this tick's pose becomes "cur", and the one before it becomes "prev"
		RwMatrix *live = RpHAnimHierarchyGetMatrixArray(hier);
		if (slot->cur != live)
			memcpy(slot->prev, slot->cur, sizeof(RwMatrix) * slot->nodes);
		memcpy(slot->cur, live, sizeof(RwMatrix) * slot->nodes);
		slot->used = true;
	}

	// a ped that stopped being drawn or animated gives its slot back
	for (int i = 0; i < MAX_BONE_SLOTS; i++) {
		BoneSlot *slot = &s_boneSlots[i];
		if (slot->entity == nil || slot->used)
			continue;
		free(slot->prev);
		free(slot->cur);
		memset(slot, 0, sizeof(*slot));
	}
}

// Blends the two poses into the matrices the skin is drawn from. The next tick
// recomputes them from the animation, so nothing here reaches the simulation.
static void
BlendSkeletonPoses(float t)
{
	for (int i = 0; i < MAX_BONE_SLOTS; i++) {
		BoneSlot *slot = &s_boneSlots[i];
		if (slot->entity == nil || !slot->used)
			continue;
		RwMatrix *live = RpHAnimHierarchyGetMatrixArray(slot->hier);
		for (int n = 0; n < slot->nodes; n++) {
			RwMatrix &out = live[n];
			const RwMatrix &from = slot->prev[n];
			const RwMatrix &to = slot->cur[n];
			out.right = from.right + (to.right - from.right) * t;
			out.up = from.up + (to.up - from.up) * t;
			out.at = from.at + (to.at - from.at) * t;
			out.pos = from.pos + (to.pos - from.pos) * t;
			out.flags = 0;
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
	}

	// and the animation poses, so a ped's limbs move between ticks too
	BlendSkeletonPoses(t);
}
