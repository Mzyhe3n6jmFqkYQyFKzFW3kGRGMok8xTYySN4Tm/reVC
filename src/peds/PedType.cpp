#include "common.h"

#include "FileMgr.h"
#include "General.h"
#include "ModLoader.h"
#include "PedType.h"
#include "SaveBuf.h"
#include <string>

CPedType *CPedType::ms_apPedType[NUM_PEDTYPES];
CPedStats *CPedStats::ms_apPedStats[NUM_PEDSTATS];

void CPedType::Initialise(void) {
  int i;

  debug("Initialising CPedType...\n");
  for (i = 0; i < NUM_PEDTYPES; i++) {
    ms_apPedType[i] = new CPedType;
    ms_apPedType[i]->m_flag = PED_FLAG_PLAYER1;
    ms_apPedType[i]->unknown1 = 0.0f;
    ms_apPedType[i]->unknown2 = 0.0f;
    // unknown3 not initialized
    ms_apPedType[i]->unknown4 = 0.0f;
    ms_apPedType[i]->unknown5 = 0.0f;
    ms_apPedType[i]->m_threats = 0;
    ms_apPedType[i]->m_avoid = 0;
  }
  debug("Loading ped data...\n");
  LoadPedData();
  debug("CPedType ready\n");
}

void CPedType::Shutdown(void) {
  int i;
  debug("Shutting down CPedType...\n");
  for (i = 0; i < NUM_PEDTYPES; i++)
    delete ms_apPedType[i];
  debug("CPedType shut down\n");
}

// One ped.dat. The game's file is read the same way it always was, but the
// merge makes a mod's file useful too: a line names its ped type, so a mod only
// has to ship the types it changes. Threat/Avoid lines belong to the type above
// them, and one that opens a file is ignored rather than indexing nothing.
void CPedType::LoadPedTypeFile(const char *path) {
  FILE *f = fopen(path, "r");
  if (f == nil) {
    debug("ped.dat: cannot open %s\n", path);
    return;
  }

  char line[256];
  char word[32];
  int type = -1;
  int lines = 0;

  while (fgets(line, sizeof(line), f)) {
    for (char *c = line; *c != '\0'; c++)
      if (*c == '\r' || *c == ',' || *c == '\t')
        *c = ' ';

    int lp = 0;
    while (line[lp] == ' ')
      lp++;
    if (line[lp] == '\0' || line[lp] == '\n' || line[lp] == '#')
      continue;

    if (sscanf(&line[lp], "%31s", word) != 1)
      continue;

    if (strcmp(word, "Threat") == 0 || strcmp(word, "Avoid") == 0) {
      if (type < 0 || type >= NUM_PEDTYPES) {
        debug("ped.dat: %s before a ped type in %s\n", word, path);
        continue;
      }

      uint32 flags = 0;
      char *p = &line[lp];
      while (*p != ' ' && *p != '\0')
        p++;
      while (*p == ' ')
        p++;

      char flag[32];
      while (sscanf(p, "%31s", flag) == 1) {
        uint32 value = FindPedFlag(flag);
        if (value == 0)
          break;
        flags |= value;
        while (*p != ' ' && *p != '\0')
          p++;
        while (*p == ' ')
          p++;
      }

      if (word[0] == 'T')
        ms_apPedType[type]->m_threats = flags;
      else
        ms_apPedType[type]->m_avoid = flags;
    } else {
      float f1, f2, f3, f4, f5;
      if (sscanf(line, "%31s %f %f %f %f %f", word, &f1, &f2, &f3, &f4, &f5) !=
          6) {
        debug("ped.dat: malformed line in %s\n", path);
        continue;
      }

      int found = FindPedType(word);
      if (found < 0 || found >= NUM_PEDTYPES) {
        debug("ped.dat: no ped type called %s\n", word);
        continue;
      }

      type = found;
      ms_apPedType[type]->m_flag = FindPedFlag(word);
      ms_apPedType[type]->unknown1 = f1 / 50.0f;
      ms_apPedType[type]->unknown2 = f2 / 50.0f;
      ms_apPedType[type]->unknown3 = f3 / 50.0f;
      ms_apPedType[type]->unknown4 = f4;
      ms_apPedType[type]->unknown5 = f5;
    }
    lines++;
  }

  fclose(f);
  debug("ped.dat: %s, %d lines\n", path, lines);
}

void CPedType::ReloadPedData(void) {
  for (int i = 0; i < NUM_PEDTYPES; i++) {
    ms_apPedType[i]->m_flag = PED_FLAG_PLAYER1;
    ms_apPedType[i]->unknown1 = 0.0f;
    ms_apPedType[i]->unknown2 = 0.0f;
    ms_apPedType[i]->unknown4 = 0.0f;
    ms_apPedType[i]->unknown5 = 0.0f;
    ms_apPedType[i]->m_threats = 0;
    ms_apPedType[i]->m_avoid = 0;
  }
  LoadPedData();
}

void CPedType::LoadPedData(void) { // absolute, so the loader cannot answer with
                                   // a mod's copy for the game file
  std::string root = CFileMgr::GetRootDirName();
  const char *replaced = CModLoader::GetOverrideFile("data\\ped.dat");
  LoadPedTypeFile(replaced ? replaced : (root + "DATA\\PED.DAT").c_str());
  if (replaced)
    debug("ped data: the game's file is replaced by %s\n", replaced);

  const char *relative = "data\\ped.dat";
  int modFiles = CModLoader::GetProvidedFileCount(relative);
  for (int i = 0; i < modFiles; i++) {
    const char *path = CModLoader::GetProvidedFile(relative, i);
    if (path != nil)
      LoadPedTypeFile(path);
  }
}

ePedType CPedType::FindPedType(char *type) {
  if (strcmp(type, "PLAYER1") == 0)
    return PEDTYPE_PLAYER1;
  if (strcmp(type, "PLAYER2") == 0)
    return PEDTYPE_PLAYER2;
  if (strcmp(type, "PLAYER3") == 0)
    return PEDTYPE_PLAYER3;
  if (strcmp(type, "PLAYER4") == 0)
    return PEDTYPE_PLAYER4;
  if (strcmp(type, "CIVMALE") == 0)
    return PEDTYPE_CIVMALE;
  if (strcmp(type, "CIVFEMALE") == 0)
    return PEDTYPE_CIVFEMALE;
  if (strcmp(type, "COP") == 0)
    return PEDTYPE_COP;
  if (strcmp(type, "GANG1") == 0)
    return PEDTYPE_GANG1;
  if (strcmp(type, "GANG2") == 0)
    return PEDTYPE_GANG2;
  if (strcmp(type, "GANG3") == 0)
    return PEDTYPE_GANG3;
  if (strcmp(type, "GANG4") == 0)
    return PEDTYPE_GANG4;
  if (strcmp(type, "GANG5") == 0)
    return PEDTYPE_GANG5;
  if (strcmp(type, "GANG6") == 0)
    return PEDTYPE_GANG6;
  if (strcmp(type, "GANG7") == 0)
    return PEDTYPE_GANG7;
  if (strcmp(type, "GANG8") == 0)
    return PEDTYPE_GANG8;
  if (strcmp(type, "GANG9") == 0)
    return PEDTYPE_GANG9;
  if (strcmp(type, "EMERGENCY") == 0)
    return PEDTYPE_EMERGENCY;
  if (strcmp(type, "FIREMAN") == 0)
    return PEDTYPE_FIREMAN;
  if (strcmp(type, "CRIMINAL") == 0)
    return PEDTYPE_CRIMINAL;
  if (strcmp(type, "SPECIAL") == 0)
    return PEDTYPE_SPECIAL;
  if (strcmp(type, "PROSTITUTE") == 0)
    return PEDTYPE_PROSTITUTE;
  Error("Unknown ped type, Pedtype.cpp");
  return NUM_PEDTYPES;
}

uint32 CPedType::FindPedFlag(char *type) {
  if (strcmp(type, "PLAYER1") == 0)
    return PED_FLAG_PLAYER1;
  if (strcmp(type, "PLAYER2") == 0)
    return PED_FLAG_PLAYER2;
  if (strcmp(type, "PLAYER3") == 0)
    return PED_FLAG_PLAYER3;
  if (strcmp(type, "PLAYER4") == 0)
    return PED_FLAG_PLAYER4;
  if (strcmp(type, "CIVMALE") == 0)
    return PED_FLAG_CIVMALE;
  if (strcmp(type, "CIVFEMALE") == 0)
    return PED_FLAG_CIVFEMALE;
  if (strcmp(type, "COP") == 0)
    return PED_FLAG_COP;
  if (strcmp(type, "GANG1") == 0)
    return PED_FLAG_GANG1;
  if (strcmp(type, "GANG2") == 0)
    return PED_FLAG_GANG2;
  if (strcmp(type, "GANG3") == 0)
    return PED_FLAG_GANG3;
  if (strcmp(type, "GANG4") == 0)
    return PED_FLAG_GANG4;
  if (strcmp(type, "GANG5") == 0)
    return PED_FLAG_GANG5;
  if (strcmp(type, "GANG6") == 0)
    return PED_FLAG_GANG6;
  if (strcmp(type, "GANG7") == 0)
    return PED_FLAG_GANG7;
  if (strcmp(type, "GANG8") == 0)
    return PED_FLAG_GANG8;
  if (strcmp(type, "GANG9") == 0)
    return PED_FLAG_GANG9;
  if (strcmp(type, "EMERGENCY") == 0)
    return PED_FLAG_EMERGENCY;
  if (strcmp(type, "FIREMAN") == 0)
    return PED_FLAG_FIREMAN;
  if (strcmp(type, "CRIMINAL") == 0)
    return PED_FLAG_CRIMINAL;
  if (strcmp(type, "SPECIAL") == 0)
    return PED_FLAG_SPECIAL;
  if (strcmp(type, "GUN") == 0)
    return PED_FLAG_GUN;
  if (strcmp(type, "COP_CAR") == 0)
    return PED_FLAG_COP_CAR;
  if (strcmp(type, "FAST_CAR") == 0)
    return PED_FLAG_FAST_CAR;
  if (strcmp(type, "EXPLOSION") == 0)
    return PED_FLAG_EXPLOSION;
  if (strcmp(type, "PROSTITUTE") == 0)
    return PED_FLAG_PROSTITUTE;
  if (strcmp(type, "DEADPEDS") == 0)
    return PED_FLAG_DEADPEDS;
  return 0;
}

void CPedType::Save(uint8 *buf, uint32 *size) {
  *size = sizeof(CPedType) * NUM_PEDTYPES + SAVE_HEADER_SIZE;
  INITSAVEBUF
  WriteSaveHeader(buf, 'P', 'T', 'P', '\0', *size - SAVE_HEADER_SIZE);
  for (int i = 0; i < NUM_PEDTYPES; i++)
    WriteSaveBuf(buf, *ms_apPedType[i]);
  VALIDATESAVEBUF(*size)
}

void CPedType::Load(uint8 *buf, uint32 size) {
  INITSAVEBUF
  // original: SkipSaveBuf(buf, SAVE_HEADER_SIZE);
  CheckSaveHeader(buf, 'P', 'T', 'P', '\0', size - SAVE_HEADER_SIZE);

  for (int i = 0; i < NUM_PEDTYPES; i++)
    ReadSaveBuf(ms_apPedType[i], buf);
  VALIDATESAVEBUF(size)
}

void CPedStats::Initialise(void) {
  int i;

  debug("Initialising CPedStats...\n");
  for (i = 0; i < NUM_PEDSTATS; i++) {
    ms_apPedStats[i] = new CPedStats;
    ms_apPedStats[i]->m_type = PEDSTAT_PLAYER;
    ms_apPedStats[i]->m_name[8] = 'R'; // WHAT?
    ms_apPedStats[i]->m_fleeDistance = 20.0f;
    ms_apPedStats[i]->m_headingChangeRate = 15.0f;
    ms_apPedStats[i]->m_fear = 50;
    ms_apPedStats[i]->m_temper = 50;
    ms_apPedStats[i]->m_lawfulness = 50;
    ms_apPedStats[i]->m_sexiness = 50;
    ms_apPedStats[i]->m_attackStrength = 1.0f;
    ms_apPedStats[i]->m_defendWeakness = 1.0f;
    ms_apPedStats[i]->m_flags = 0;
  }
  debug("Loading pedstats data...\n");
  CPedStats::LoadPedStats();
  debug("CPedStats ready\n");
}

void CPedStats::Shutdown(void) {
  int i;
  debug("Shutting down CPedStats...\n");
  for (i = 0; i < NUM_PEDSTATS; i++)
    delete ms_apPedStats[i];
  debug("CPedStats shut down\n");
}

// Parses one pedstats file. The game's own file is positional, because the
// format says the name is ignored and the line number is the type; a mod's file
// is merged by name instead, which is what the name is good for.
static bool LoadPedStatsFile(const char *path, bool base) {
  FILE *f = fopen(path, "r");
  if (f == nil) {
    debug("pedstats: cannot open %s\n", path);
    return false;
  }

  char line[256];
  char name[32];
  int type = 0;
  int lines = 0;

  while (fgets(line, sizeof(line), f)) {
    for (char *c = line; *c != '\0'; c++)
      if (*c == '\r' || *c == ',' || *c == '\t')
        *c = ' ';

    int lp = 0;
    while (line[lp] != '\0' && line[lp] <= ' ')
      lp++;
    if (line[lp] == '\0' || line[lp] == '#')
      continue;

    float fleeDist, headingChangeRate, attackStrength, defendWeakness;
    int fear, temper, lawfullness, sexiness, flags;
    if (sscanf(&line[lp], "%31s %f %f %d %d %d %d %f %f %d", name, &fleeDist,
               &headingChangeRate, &fear, &temper, &lawfullness, &sexiness,
               &attackStrength, &defendWeakness, &flags) != 10) {
      debug("pedstats: malformed line in %s\n", path);
      continue;
    }

    int id = base ? type : (int)CPedStats::GetPedStatType(name);
    if (id < 0 || id >= NUM_PEDSTATS) {
      debug("pedstats: no entry called %s, line ignored\n", name);
      continue;
    }

    CPedStats *stats = CPedStats::ms_apPedStats[id];
    stats->m_type = (ePedStats)id;
    strncpy(stats->m_name, name, 24);
    stats->m_fleeDistance = fleeDist;
    stats->m_headingChangeRate = headingChangeRate;
    stats->m_fear = fear;
    stats->m_temper = temper;
    stats->m_lawfulness = lawfullness;
    stats->m_sexiness = sexiness;
    stats->m_attackStrength = attackStrength;
    stats->m_defendWeakness = defendWeakness;
    stats->m_flags = flags;

    if (base)
      type++;
    lines++;
  }

  fclose(f);
  debug("pedstats: %s, %d entries\n", path, lines);
  return true;
}

void CPedStats::LoadPedStats(void) {
  // the game's file first, by absolute path so the modloader does not answer
  // with a mod's copy as if it were the original
  std::string root = CFileMgr::GetRootDirName();
  const char *replaced = CModLoader::GetOverrideFile("data\\pedstats.dat");
  LoadPedStatsFile(replaced ? replaced : (root + "DATA\\PEDSTATS.DAT").c_str(),
                   true);
  if (replaced)
    debug("ped stats: the game's file is replaced by %s\n", replaced);

  const char *relative = "data\\pedstats.dat";
  int modFiles = CModLoader::GetProvidedFileCount(relative);
  for (int i = 0; i < modFiles; i++) {
    const char *path = CModLoader::GetProvidedFile(relative, i);
    if (path != nil)
      LoadPedStatsFile(path, false);
  }
}
ePedStats CPedStats::GetPedStatType(char *name) {
  for (uint16 type = 0; type < NUM_PEDSTATS; type++)
    if (!CGeneral::faststrcmp(ms_apPedStats[type]->m_name, name))
      return (ePedStats)type;

  return NUM_PEDSTATS;
}
