#include "common.h"

#include "AnimManager.h"
#include "General.h"
#include "ModelInfo.h"
#include "NodeName.h"
#include "RwHelper.h"
#include "VisibilityPlugins.h"

void CClumpModelInfo::DeleteRwObject(void) {
  if (m_clump) {
    RpClumpDestroy(m_clump);
    m_clump = nil;
    RemoveTexDictionaryRef();
    if (GetAnimFileIndex() != -1)
      CAnimManager::RemoveAnimBlockRef(GetAnimFileIndex());
  }
}

static RpAtomic *SetHierarchyForSkinAtomic(RpAtomic *atomic, void *data) {
  RpSkinAtomicSetHAnimHierarchy(atomic, (RpHAnimHierarchy *)data);
  return nil;
}

RwObject *CClumpModelInfo::CreateInstance(void) {
  if (m_clump == nil)
    return nil;
  RpClump *clone = RpClumpClone(m_clump);
  if (IsClumpSkinned(clone)) {
    RpHAnimHierarchy *hier;
    RpHAnimAnimation *anim;

    hier = GetAnimHierarchyFromClump(clone);
    assert(hier);
    RpClumpForAllAtomics(clone, SetHierarchyForSkinAtomic, hier);
    anim = HAnimAnimationCreateForHierarchy(hier);
    RpHAnimHierarchySetCurrentAnim(hier, anim);
    RpHAnimHierarchySetFlags(
        hier, (RpHAnimHierarchyFlag)(rpHANIMHIERARCHYUPDATEMODELLINGMATRICES |
                                     rpHANIMHIERARCHYUPDATELTMS));
  }
  return (RwObject *)clone;
}

RwObject *CClumpModelInfo::CreateInstance(RwMatrix *m) {
  if (m_clump) {
    RpClump *clump = (RpClump *)CreateInstance();
    *RwFrameGetMatrix(RpClumpGetFrame(clump)) = *m;
    return (RwObject *)clump;
  }
  return nil;
}

RpAtomic *CClumpModelInfo::SetAtomicRendererCB(RpAtomic *atomic, void *data) {
  CVisibilityPlugins::SetAtomicRenderCallback(atomic,
                                              (RpAtomicCallBackRender)data);
  return atomic;
}

void CClumpModelInfo::SetClump(RpClump *clump) {
  m_clump = clump;
  CVisibilityPlugins::SetClumpModelInfo(m_clump, this);
  AddTexDictionaryRef();
  if (GetAnimFileIndex() != -1)
    CAnimManager::AddAnimBlockRef(GetAnimFileIndex());
  if (IsClumpSkinned(clump)) {
    int i;
    RpHAnimHierarchy *hier;
    RpAtomic *skinAtomic;
    RpSkin *skin;

    hier = GetAnimHierarchyFromClump(clump);
    assert(hier);
    RpClumpForAllAtomics(clump, SetHierarchyForSkinAtomic, hier);
    skinAtomic = GetFirstAtomic(clump);

    assert(skinAtomic);
    skin = RpSkinGeometryGetSkin(RpAtomicGetGeometry(skinAtomic));
    // ignore const
    for (i = 0; i < RpGeometryGetNumVertices(RpAtomicGetGeometry(skinAtomic));
         i++) {
      RwMatrixWeights *weights =
          (RwMatrixWeights *)&RpSkinGetVertexBoneWeights(skin)[i];
      float sum = weights->w0 + weights->w1 + weights->w2 + weights->w3;
      weights->w0 /= sum;
      weights->w1 /= sum;
      weights->w2 /= sum;
      weights->w3 /= sum;
    }
    RpHAnimHierarchySetFlags(
        hier, (RpHAnimHierarchyFlag)(rpHANIMHIERARCHYUPDATEMODELLINGMATRICES |
                                     rpHANIMHIERARCHYUPDATELTMS));
  }
}

void CClumpModelInfo::SetAnimFile(const char *file) {
  if (strcasecmp(file, "null") == 0) {
    // no anim file for this definition, and no name from an earlier one
    m_animFileIndex = -1;
    return;
  }

  m_animFileName = new char[strlen(file) + 1];
  strcpy(m_animFileName, file);
}

void CClumpModelInfo::ConvertAnimFileIndex(void) {
  // The union holds -1, a string pointer before the conversion, or a small
  // block index after it. A slot that was reused can hold something that is
  // not a string at all: only a readable name is resolved and freed.
  if (m_animFileIndex == -1 || (uintptr)m_animFileName <= 0x10000)
    return;

  if (!CAnimManager::IsReadableString(m_animFileName)) {
    m_animFileIndex = -1;
    return;
  }
  int32 index = CAnimManager::GetAnimationBlockIndex(m_animFileName);
  if (index == -1) {
    // The IDEs are read before the image directory is scanned, so the block
    // table can still be empty on the first ask. Keeping the name lets the
    // next ask resolve it; caching -1 here left the model without its
    // animations for good, which is a rider standing on his bike.
    static int32 reported;
    if (reported < 8) {
      reported++;
      debug("anims: %s wants the anim block %s, which is not registered yet\n",
            GetModelName(), m_animFileName);
    }
    return;
  }
  delete[] m_animFileName;
  m_animFileName = nil;
  m_animFileIndex = index;
}

int CClumpModelInfo::GetAnimFileIndex(void) {
  // Reading the IDEs writes the anim file names again, and a model can be
  // asked for its block before the pass that converts them: resolve it now.
  // The test keeps a small index from being read as a pointer.
  if (m_animFileIndex == -1 || (uintptr)m_animFileName <= 0x10000)
    return m_animFileIndex;
  ConvertAnimFileIndex();
  if ((uintptr)m_animFileName > 0x10000)
    return -1; // still a name: the block table does not have it yet
  return m_animFileIndex;
}

void CClumpModelInfo::SetFrameIds(RwObjectNameIdAssocation *assocs) {
  int32 i;
  RwObjectNameAssociation objname;

  for (i = 0; assocs[i].name; i++)
    if ((assocs[i].flags & CLUMP_FLAG_NO_HIERID) == 0) {
      objname.frame = nil;
      objname.name = assocs[i].name;
      RwFrameForAllChildren(RpClumpGetFrame(m_clump),
                            FindFrameFromNameWithoutIdCB, &objname);
      if (objname.frame)
        CVisibilityPlugins::SetFrameHierarchyId(objname.frame,
                                                assocs[i].hierId);
    }
}

RwFrame *CClumpModelInfo::FindFrameFromIdCB(RwFrame *frame, void *data) {
  RwObjectIdAssociation *assoc = (RwObjectIdAssociation *)data;

  if (CVisibilityPlugins::GetFrameHierarchyId(frame) == assoc->id) {
    assoc->frame = frame;
    return nil;
  }
  RwFrameForAllChildren(frame, FindFrameFromIdCB, assoc);
  return assoc->frame ? nil : frame;
}

// unused
RwFrame *CClumpModelInfo::FindFrameFromNameCB(RwFrame *frame, void *data) {
  RwObjectNameAssociation *assoc = (RwObjectNameAssociation *)data;

  if (!CGeneral::faststricmp(GetFrameNodeName(frame), assoc->name)) {
    assoc->frame = frame;
    return nil;
  }
  RwFrameForAllChildren(frame, FindFrameFromNameCB, assoc);
  return assoc->frame ? nil : frame;
}

RwFrame *CClumpModelInfo::FindFrameFromNameWithoutIdCB(RwFrame *frame,
                                                       void *data) {
  RwObjectNameAssociation *assoc = (RwObjectNameAssociation *)data;

  if (CVisibilityPlugins::GetFrameHierarchyId(frame) == 0 &&
      !CGeneral::faststricmp(GetFrameNodeName(frame), assoc->name)) {
    assoc->frame = frame;
    return nil;
  }
  RwFrameForAllChildren(frame, FindFrameFromNameWithoutIdCB, assoc);
  return assoc->frame ? nil : frame;
}

RwFrame *CClumpModelInfo::FillFrameArrayCB(RwFrame *frame, void *data) {
  int32 id;
  RwFrame **frames = (RwFrame **)data;
  id = CVisibilityPlugins::GetFrameHierarchyId(frame);
  if (id > 0)
    frames[id] = frame;
  RwFrameForAllChildren(frame, FillFrameArrayCB, data);
  return frame;
}

void CClumpModelInfo::FillFrameArray(RpClump *clump, RwFrame **frames) {
  RwFrameForAllChildren(RpClumpGetFrame(clump), FillFrameArrayCB, frames);
}

RwFrame *CClumpModelInfo::GetFrameFromId(RpClump *clump, int32 id) {
  RwObjectIdAssociation assoc;
  assoc.id = id;
  assoc.frame = nil;
  RwFrameForAllChildren(RpClumpGetFrame(clump), FindFrameFromIdCB, &assoc);
  return assoc.frame;
}
