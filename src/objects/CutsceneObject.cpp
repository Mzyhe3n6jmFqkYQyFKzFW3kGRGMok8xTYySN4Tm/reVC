#include "common.h"

#include "AnimBlendClumpData.h"
#include "Bones.h"
#include "CutsceneMgr.h"
#include "CutsceneObject.h"
#include "CutsceneShadow.h"
#include "Directory.h"
#include "FileMgr.h"
#include "Lights.h"
#include "ModelIndices.h"
#include "PointLights.h"
#include "Renderer.h"
#include "RpAnimBlend.h"
#include "RwHelper.h"
#include "Shadows.h"
#include "Streaming.h"
#include "Timecycle.h"
#include "main.h"

CCutsceneObject::CCutsceneObject(void) {
  SetStatus(STATUS_SIMPLE);
  bUsesCollision = false;
  bStreamingDontDelete = true;
  ObjectCreatedBy = CUTSCENE_OBJECT;
  m_fMass = 1.0f;
  m_fTurnMass = 1.0f;

  m_pAttachTo = nil;
  m_pAttachmentObject = nil;
  m_pShadow = nil;
}

CCutsceneObject::~CCutsceneObject(void) {
  if (m_pShadow) {
    delete m_pShadow;
    m_pShadow = nil;
  }
}

void CCutsceneObject::SetModelIndex(uint32 id) {
  CEntity::SetModelIndex(id);
  assert(RwObjectGetType(m_rwObject) == rpCLUMP);
  RpAnimBlendClumpInit((RpClump *)m_rwObject);
  (*RPANIMBLENDCLUMPDATA(m_rwObject))->velocity3d = &m_vecMoveSpeed;
  (*RPANIMBLENDCLUMPDATA(m_rwObject))->frames[0].flag |=
      AnimBlendFrameData::VELOCITY_EXTRACTION_3D;
}

void CCutsceneObject::CreateShadow(void) {
  if (IsPedModel(GetModelIndex())) {
    m_pShadow = new CCutsceneShadow();
    if (!m_pShadow->IsInitialized())
      m_pShadow->Create(m_rwObject, 6, true, 4, true);
  }
}

void CCutsceneObject::ProcessControl(void) {
  CPhysical::ProcessControl();

  if (m_pAttachTo) {
    if (m_pAttachmentObject)
      GetMatrix() = CMatrix((RwMatrix *)m_pAttachTo);
    else
      GetMatrix() = CMatrix(RwFrameGetLTM((RwFrame *)m_pAttachTo));
  } else {
    if (CTimer::GetTimeStep() < 1 / 100.0f)
      m_vecMoveSpeed *= 100.0f;
    else
      m_vecMoveSpeed *= 1.0f / CTimer::GetTimeStep();

    ApplyMoveSpeed();
  }
}

static RpMaterial *MaterialSetAlpha(RpMaterial *material, void *data) {
  ((RwRGBA *)RpMaterialGetColor(material))->alpha = (uint8)(uintptr)data;
  return material;
}

void CCutsceneObject::PreRender(void) {
  if (m_pAttachTo) {
    if (m_pAttachmentObject) {
      m_pAttachmentObject->UpdateRpHAnim();
      GetMatrix() = CMatrix((RwMatrix *)m_pAttachTo);
    } else
      GetMatrix() = CMatrix(RwFrameGetLTM((RwFrame *)m_pAttachTo));

    if (RwObjectGetType(m_rwObject) == rpCLUMP && IsClumpSkinned(GetClump())) {
      RpAtomic *atomic = GetFirstAtomic(GetClump());
      atomic->boundingSphere.center =
          (*RPANIMBLENDCLUMPDATA(GetClump()))->frames[0].hanimFrame->t;
    }
  }

  if (RwObjectGetType(m_rwObject) == rpCLUMP)
    UpdateRpHAnim();

  if (IsPedModel(GetModelIndex())) {
    if (m_pShadow == nil) {
      CShadows::StoreShadowForPedObject(
          this,
          CTimeCycle::m_fShadowDisplacementX[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowDisplacementY[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowFrontX[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowFrontY[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowSideX[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowSideY[CTimeCycle::m_CurrentStoredValue]);
    } else {
      if (m_pShadow->IsInitialized())
        m_pShadow->UpdateForCutscene();

      CShadows::StoreShadowForCutscenePedObject(
          this,
          CTimeCycle::m_fShadowDisplacementX[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowDisplacementY[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowFrontX[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowFrontY[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowSideX[CTimeCycle::m_CurrentStoredValue],
          CTimeCycle::m_fShadowSideY[CTimeCycle::m_CurrentStoredValue]);
    }

    // For some reason xbox/android limbs are transparent here...
    RpGeometry *geometry = RpAtomicGetGeometry(GetFirstAtomic(GetClump()));
    RpGeometrySetFlags(geometry, RpGeometryGetFlags(geometry) |
                                     rpGEOMETRYMODULATEMATERIALCOLOR);
    RpGeometryForAllMaterials(geometry, MaterialSetAlpha, (void *)255);
  }
}

void CCutsceneObject::Render(void) {
  SetCullMode(rwCULLMODECULLNONE);
  CObject::Render();
  SetCullMode(rwCULLMODECULLBACK);
}

bool CCutsceneObject::SetupLighting(void) {
  ActivateDirectional();
  SetAmbientColoursForPedsCarsAndObjects();

  if (bRenderScorched) {
    WorldReplaceNormalLightsWithScorched(Scene.world, 0.1f);
  } else {
    CVector coors = GetPosition();
    float lighting = CPointLights::GenerateLightsAffectingObject(&coors);
    if (lighting != 1.0f) {
      SetAmbientAndDirectionalColours(lighting);
      return true;
    }
  }

  return false;
}

void CCutsceneObject::RemoveLighting(bool reset) {
  CRenderer::RemoveVehiclePedLights(this, reset);
}

CCutsceneHead::CCutsceneHead(CObject *parent) {
  m_pParentObject = parent;
  m_pParentHead = nil;
  m_bParentSkinned = false;

  if (parent == nil || parent->GetClump() == nil) {
    debug("Cutscene head: the body has no clump\n");
    return;
  }

  // A skinned body carries its head in the skin hierarchy, so the head bone
  // matrix is all there is to follow and there is no separate head atomic to
  // switch off. A plain clump has a "Shead" node whose atomic is hidden, the
  // way the original game did it.
  if (IsClumpSkinned(parent->GetClump())) {
    m_bParentSkinned = true;
    debug("Cutscene head: the body is skinned, its own head stays visible\n");
  } else if (AnimBlendFrameData *frame =
                 RpAnimBlendClumpFindFrame(parent->GetClump(), "Shead")) {
    m_pParentHead = frame->frame;
    if (RpAtomic *atomic = (RpAtomic *)GetFirstObject(m_pParentHead))
      RpAtomicSetFlags(atomic, RpAtomicGetFlags(atomic) & ~rpATOMICRENDER);
  } else {
    debug("Cutscene head: the body has no Shead node\n");
  }
}

// Puts the head where the body's head is. The 90 degrees about Y is the
// original's correction for the head model's own axes.
void CCutsceneHead::PlaceOnParentHead(void) {
  if (m_pParentObject == nil)
    return;

  CMatrix rotateY;
  rotateY.SetRotateY(HALFPI);

  if (m_bParentSkinned) {
    RpHAnimHierarchy *hier =
        GetAnimHierarchyFromSkinClump(m_pParentObject->GetClump());
    if (hier == nil)
      return;
    RwInt32 head = RpHAnimIDGetIndex(hier, BONE_head);
    if (head < 0)
      return;
    GetMatrix() =
        CMatrix(&RpHAnimHierarchyGetMatrixArray(hier)[head]) * rotateY;
  } else {
    if (m_pParentHead == nil)
      return;
    GetMatrix() = CMatrix(RwFrameGetLTM(m_pParentHead)) * rotateY;
  }
  UpdateRwFrame();
}

void CCutsceneHead::ProcessControl(void) {
  CPhysical::ProcessControl();
  PlaceOnParentHead();

  // the head plays a separate .anm through the skin hierarchy, not the
  // cutscene's IFP, so its clock is advanced here
  if (RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(GetClump()))
    RpHAnimHierarchyAddAnimTime(hier, CTimer::GetTimeStepNonClippedInSeconds());
}

void CCutsceneHead::PreRender(void) { PlaceOnParentHead(); }

void CCutsceneHead::Render(void) {
  PlaceOnParentHead();
  if (RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(GetClump()))
    RpHAnimHierarchyUpdateMatrices(hier);
  CObject::Render();
}

// Loads one face animation and plays it on the head's own hierarchy. The file
// is <animName>.anm in CUTS.IMG, a separate file from the cutscene's IFP, so a
// missing one is a note in the log rather than a crash.
void CCutsceneHead::PlayAnimation(const char *animName) {
  if (GetFirstAtomic(GetClump()) == nil) {
    debug("Cutscene head: no atomic for %s\n", animName);
    return;
  }

  RpHAnimHierarchy *hier = GetAnimHierarchyFromSkinClump(GetClump());
  if (hier == nil) {
    debug("Cutscene head: %s is not skinned, its animation cannot play\n",
          animName);
    return;
  }

  char file[32];
  sprintf(file, "%s.anm", animName);

  uint32 offset, size;
  if (CCutsceneMgr::ms_pCutsceneDir == nil ||
      !CCutsceneMgr::ms_pCutsceneDir->FindItem(file, offset, size)) {
    debug("Cutscene head: CUTS.IMG has no %s\n", file);
    return;
  }

  RwStream *stream =
      RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, "ANIM\\CUTS.IMG");
  if (stream == nil) {
    debug("Cutscene head: cannot open ANIM\\CUTS.IMG\n");
    return;
  }

  CStreaming::MakeSpaceFor(size << 11);
  CStreaming::ImGonnaUseStreamingMemory();
  RwStreamSkip(stream, offset << 11);
  if (RwStreamFindChunk(stream, rwID_HANIMANIMATION, nil, nil)) {
    RpHAnimAnimation *anim = RpHAnimAnimationStreamRead(stream);
    if (anim != nil) {
      RpHAnimHierarchySetCurrentAnim(hier, anim);
      debug("Cutscene head: playing %s\n", file);
    }
  }
  CStreaming::IHaveUsedStreamingMemory();
  RwStreamClose(stream, nil);
}
