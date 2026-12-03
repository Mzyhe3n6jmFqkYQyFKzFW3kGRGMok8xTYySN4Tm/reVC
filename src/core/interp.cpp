#include "common.h"
#include "interp.h"
#include "Camera.h"
#include "Timer.h"
#include "World.h"
#include "Physical.h"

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
			// a ped is skinned: its pose comes from the animation, so only
			// the position is blended and the mesh follows through the
			// UpdateRpHAnim call in CPed::PreRender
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
}
