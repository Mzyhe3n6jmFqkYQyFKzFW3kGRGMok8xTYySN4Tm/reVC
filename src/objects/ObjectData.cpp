#include "common.h"
#include "crossplatform.h"

#include "FileMgr.h"
#include "ModLoader.h"
#include "ModelInfo.h"
#include "Object.h"
#include "ObjectData.h"
#include "main.h"
#include <string>

CObjectInfo CObjectData::ms_aObjectInfo[NUMOBJECTINFO];

// Reads one object.dat. The game's file is positional: every line takes the
// next free object info id, and objects that look like the defaults share entry
// 0..3. A mod's file is matched by object name instead and overwrites the entry
// its model already has, so the ids the game's file assigned stay as they are.
static void LoadObjectDataFile(const char *path, bool base,
                               CObjectInfo *table) {
  FILE *f = fcaseopen(path, "r");
  if (f == nil) {
    debug("object.dat: cannot open %s\n", path);
    return;
  }

  int id = 4;
  int lines = 0;
  char line[1024];
  char name[256];

  while (fgets(line, sizeof(line), f)) {
    char *semi = strchr(line, ';');
    if (semi != nil)
      *semi = '\0';
    if (line[0] == '*')
      break;

    for (char *c = line; *c != '\0'; c++)
      if (*c == ',')
        *c = ' ';

    int lp = 0;
    while (line[lp] != '\0' && line[lp] <= ' ')
      lp++;
    if (line[lp] == '\0')
      continue;

    float percentSubmerged;
    int damageEffect, responseCase, camAvoid;
    CObjectInfo info;
    memset(&info, 0, sizeof(info));
    if (sscanf(&line[lp], "%255s %f %f %f %f %f %f %f %d %d %d", name,
               &info.m_fMass, &info.m_fTurnMass, &info.m_fAirResistance,
               &info.m_fElasticity, &percentSubmerged, &info.m_fUprootLimit,
               &info.m_fCollisionDamageMultiplier, &damageEffect, &responseCase,
               &camAvoid) != 11) {
      debug("object.dat: malformed line in %s\n", path);
      continue;
    }

    if (percentSubmerged == 0.0f)
      percentSubmerged = 1.0f;
    info.m_fBuoyancy = 100.0f / percentSubmerged * GRAVITY * info.m_fMass;
    info.m_nCollisionDamageEffect = damageEffect;
    info.m_nSpecialCollisionResponseCases = responseCase;
    info.m_bCameraToAvoidThisObject = camAvoid;

    CBaseModelInfo *mi = CModelInfo::GetModelInfo(name, nil);
    if (mi == nil) {
      debug("CObjectData: Cannot find object %s\n", name);
      continue;
    }

    if (!base) {
      int slot = mi->GetObjectID();
      if (slot < 4) {
        debug("object.dat: %s shares a default entry, not merged\n", name);
        continue;
      }
      table[slot] = info;
      lines++;
      continue;
    }

    if (id >= NUMOBJECTINFO)
      break;
    table[id] = info;
    if (table[0].m_fMass != info.m_fMass ||
        table[0].m_fCollisionDamageMultiplier !=
            info.m_fCollisionDamageMultiplier ||
        table[0].m_nCollisionDamageEffect != info.m_nCollisionDamageEffect ||
        ((table[0].m_nSpecialCollisionResponseCases !=
          info.m_nSpecialCollisionResponseCases) &&
         (table[2].m_nSpecialCollisionResponseCases !=
          info.m_nSpecialCollisionResponseCases))) {
      mi->SetObjectID(id++);
    } else if (table[0].m_nSpecialCollisionResponseCases ==
               info.m_nSpecialCollisionResponseCases) {
      if (table[0].m_bCameraToAvoidThisObject ==
          info.m_bCameraToAvoidThisObject)
        mi->SetObjectID(0);
      else
        mi->SetObjectID(1);
    } else if (table[2].m_bCameraToAvoidThisObject ==
               info.m_bCameraToAvoidThisObject)
      mi->SetObjectID(2);
    else
      mi->SetObjectID(3);
    lines++;
  }

  fclose(f);
  debug("object.dat: %s, %d entries\n", path, lines);
}
// Another ugly file reader
void CObjectData::Initialise(const char *filename) {
  char *p, *lp;
  char line[1024], name[256];
  int id;
  float percentSubmerged;
  int damageEffect, responseCase, camAvoid;
  CBaseModelInfo *mi;

  ms_aObjectInfo[0].m_fMass = 99999.0f;
  ms_aObjectInfo[0].m_fTurnMass = 99999.0f;
  ms_aObjectInfo[0].m_fAirResistance = 0.99f;
  ms_aObjectInfo[0].m_fElasticity = 0.1f;
  ms_aObjectInfo[0].m_fBuoyancy = GRAVITY * ms_aObjectInfo[0].m_fMass * 2.0f;
  ms_aObjectInfo[0].m_fUprootLimit = 0.0f;
  ms_aObjectInfo[0].m_fCollisionDamageMultiplier = 1.0f;
  ms_aObjectInfo[0].m_nCollisionDamageEffect = 0;
  ms_aObjectInfo[0].m_nSpecialCollisionResponseCases = 0;
  ms_aObjectInfo[0].m_bCameraToAvoidThisObject = false;

  ms_aObjectInfo[1].m_fMass = 99999.0f;
  ms_aObjectInfo[1].m_fTurnMass = 99999.0f;
  ms_aObjectInfo[1].m_fAirResistance = 0.99f;
  ms_aObjectInfo[1].m_fElasticity = 0.1f;
  ms_aObjectInfo[1].m_fBuoyancy = ms_aObjectInfo[0].m_fBuoyancy;
  ms_aObjectInfo[1].m_fUprootLimit = 0.0f;
  ms_aObjectInfo[1].m_fCollisionDamageMultiplier = 1.0f;
  ms_aObjectInfo[1].m_nCollisionDamageEffect = 0;
  ms_aObjectInfo[1].m_nSpecialCollisionResponseCases = 0;
  ms_aObjectInfo[1].m_bCameraToAvoidThisObject = true;

  ms_aObjectInfo[2].m_fMass = 99999.0f;
  ms_aObjectInfo[2].m_fTurnMass = 99999.0f;
  ms_aObjectInfo[2].m_fAirResistance = 0.99f;
  ms_aObjectInfo[2].m_fElasticity = 0.1f;
  ms_aObjectInfo[2].m_fBuoyancy = ms_aObjectInfo[0].m_fBuoyancy;
  ms_aObjectInfo[2].m_fUprootLimit = 0.0f;
  ms_aObjectInfo[2].m_fCollisionDamageMultiplier = 1.0f;
  ms_aObjectInfo[2].m_nCollisionDamageEffect = 0;
  ms_aObjectInfo[2].m_bCameraToAvoidThisObject = false;
  ms_aObjectInfo[2].m_nSpecialCollisionResponseCases = 4;

  ms_aObjectInfo[3].m_fMass = 99999.0f;
  ms_aObjectInfo[3].m_fTurnMass = 99999.0f;
  ms_aObjectInfo[3].m_fAirResistance = 0.99f;
  ms_aObjectInfo[3].m_fElasticity = 0.1f;
  ms_aObjectInfo[3].m_fBuoyancy = ms_aObjectInfo[0].m_fBuoyancy;
  ms_aObjectInfo[3].m_fUprootLimit = 0.0f;
  ms_aObjectInfo[3].m_fCollisionDamageMultiplier = 1.0f;
  ms_aObjectInfo[3].m_nCollisionDamageEffect = 0;
  ms_aObjectInfo[3].m_nSpecialCollisionResponseCases = 4;
  ms_aObjectInfo[3].m_bCameraToAvoidThisObject = true;

  CFileMgr::SetDir("");

  // the game's file first, by absolute path so the modloader cannot answer
  // with a mod's copy as if it were the original
  std::string root = CFileMgr::GetRootDirName();
  const char *replaced = CModLoader::GetOverrideFile("data\\object.dat");
  LoadObjectDataFile(replaced ? replaced : (root + filename).c_str(), true,
                     ms_aObjectInfo);
  if (replaced)
    debug("object data: the game's file is replaced by %s\n", replaced);

  // then every mod's file, matched by object name against the ids the game's
  // file just assigned
  const char *relative = "data\\object.dat";
  int modFiles = CModLoader::GetProvidedFileCount(relative);
  for (int i = 0; i < modFiles; i++) {
    const char *modPath = CModLoader::GetProvidedFile(relative, i);
    if (modPath != nil)
      LoadObjectDataFile(modPath, false, ms_aObjectInfo);
  }
}

void CObjectData::SetObjectData(int32 modelId, CObject &object) {
  CObjectInfo *objinfo;

  if (CModelInfo::GetModelInfo(modelId)->GetObjectID() == -1)
    return;

  objinfo = &ms_aObjectInfo[CModelInfo::GetModelInfo(modelId)->GetObjectID()];

  object.m_fMass = objinfo->m_fMass;
  object.m_fTurnMass = objinfo->m_fTurnMass;
  object.m_fAirResistance = objinfo->m_fAirResistance;
  object.m_fElasticity = objinfo->m_fElasticity;
  object.m_fBuoyancy = objinfo->m_fBuoyancy;
  object.m_fUprootLimit = objinfo->m_fUprootLimit;
  object.m_fCollisionDamageMultiplier = objinfo->m_fCollisionDamageMultiplier;
  object.m_nCollisionDamageEffect = objinfo->m_nCollisionDamageEffect;
  object.m_nSpecialCollisionResponseCases =
      objinfo->m_nSpecialCollisionResponseCases;
  object.m_bCameraToAvoidThisObject = objinfo->m_bCameraToAvoidThisObject;
  if (object.m_fMass >= 99998.0f) {
    object.bInfiniteMass = true;
    object.m_phy_flagA08 = true;
    object.bAffectedByGravity = false;
    object.bExplosionProof = true;
  }
}
