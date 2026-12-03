#include "common.h"
#include "interp.h"
#include "Camera.h"
#include "Timer.h"
#include "World.h"
#include "Physical.h"
#include "Placeable.h"

static CMatrix s_prevCamera;
static bool s_hasPrevCamera;

static void
BlendMatrix(const CMatrix &from, const CMatrix &to, float t, CMatrix &out)
{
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
		phys->m_prevMatrix.CopyOnlyMatrix(phys->GetMatrix());
		phys->m_prevMatrixValid = true;
	}
}

void
InterpApplyRender(void)
{
	if (!s_hasPrevCamera)
		return;

	float t = CTimer::GetLogicFraction();
	if (t <= 0.001f || t >= 0.999f)
		return;

	if (TheCamera.m_pRwCamera) {
		CMatrix m;
		BlendMatrix(s_prevCamera, TheCamera.GetMatrix(), t, m);
		RwFrame *frame = RwCameraGetFrame(TheCamera.m_pRwCamera);
		RwMatrix *rwm = RwFrameGetMatrix(frame);
		rwm->right = m.GetRight();
		rwm->up = m.GetUp();
		rwm->at = m.GetForward();
		rwm->pos = m.GetPosition();
		RwMatrixUpdate(rwm);
		RwFrameUpdateObjects(frame);
	}

	CPtrList &list = CWorld::GetMovingEntityList();
	for (CPtrNode *node = list.first; node; node = node->next) {
		CPhysical *phys = (CPhysical*)node->item;
		if (!phys || phys->m_rwObject == nil || !phys->m_prevMatrixValid)
			continue;
		// position only: rotating the root under a skinned ped tears the mesh,
		// and blending the basis of a vehicle can flip its handedness, which
		// made doors open on the wrong side. Orientation snaps on the tick.
		CMatrix m;
		m.CopyOnlyMatrix(phys->GetMatrix());
		m.GetPosition() = phys->m_prevMatrix.GetPosition() +
		                  (phys->GetMatrix().GetPosition() - phys->m_prevMatrix.GetPosition()) * t;
		phys->GetMatrix().UpdateRWFrom(m);
	}
}
