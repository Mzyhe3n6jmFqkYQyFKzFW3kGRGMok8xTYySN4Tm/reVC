#ifndef __GTA_CUTSCENEOBJECT_H__
#define __GTA_CUTSCENEOBJECT_H__

#include "Object.h"

class CCutsceneShadow;

class CCutsceneObject : public CObject {
public:
  CCutsceneShadow *m_pShadow;
  void *m_pAttachTo;
  CObject *m_pAttachmentObject;

  CCutsceneObject(void);
  ~CCutsceneObject(void);

  void SetModelIndex(uint32 id);
  void CreateShadow(void);
  void ProcessControl(void);
  void PreRender(void);
  void Render(void);
  bool SetupLighting(void);
  void RemoveLighting(bool reset);
};

// A cutscene head: a model that stands in for a cutscene object's own head so
// that a face animation of its own can play on it. CREATE_CUTSCENE_HEAD makes
// one out of a body object and a model, and SET_CUTSCENE_HEAD_ANIM gives it the
// animation CUTS.IMG holds as <cutscene>_<anim>.anm.
//
// The head follows the body's head bone every frame, and keeps its own
// rendering hierarchy, so its animation runs on the head's clock rather than
// the cutscene's IFP. It is one of the cutscene's objects, so CLEAR_CUTSCENE
// deletes it with the rest.
class CCutsceneHead : public CCutsceneObject {
  CObject *m_pParentObject;
  // the body's head node, for a body that is a plain clump; a skinned body
  // has no such node and the head bone matrix is used instead
  RwFrame *m_pParentHead;
  bool m_bParentSkinned;

  void PlaceOnParentHead(void);

public:
  CCutsceneHead(CObject *parent);

  void ProcessControl(void);
  void PreRender(void);
  void Render(void);
  void PlayAnimation(const char *animName);
};

#endif // __GTA_CUTSCENEOBJECT_H__
