#ifndef __GTA_SCRIPT_H__
#define __GTA_SCRIPT_H__
#include "Font.h"
#include "Ped.h"
#include "PedType.h"
#include "Sprite2d.h"
#include "Text.h"

class CEntity;
class CBuilding;
class CPhysical;
class CVehicle;
class CPed;
class CObject;
class CPlayerInfo;

void FlushLog();
#define script_assert(_Expression)                                             \
  FlushLog();                                                                  \
  assert(_Expression);

#define PICKUP_PLACEMENT_OFFSET (0.5f)
#define PED_FIND_Z_OFFSET (5.0f)
#define COP_PED_FIND_Z_OFFSET (10.0f)

#define SPHERE_MARKER_R (252)
#define SPHERE_MARKER_G (138)
#define SPHERE_MARKER_B (242)
#define SPHERE_MARKER_A (228)
#define SPHERE_MARKER_PULSE_PERIOD 2048
#define SPHERE_MARKER_PULSE_FRACTION 0.1f

#ifdef USE_PRECISE_MEASUREMENT_CONVERTION
#define MILES_IN_METER (0.000621371192f)
#define METERS_IN_FOOT (0.3048f)
#define FEET_IN_METER (3.28084f)
#else
#define MILES_IN_METER (1 / 1670.f)
#define METERS_IN_FOOT (0.3f)
#define FEET_IN_METER (3.33f)
#endif

#define KEY_LENGTH_IN_SCRIPT (8)

// #define GTA_SCRIPT_COLLECTIVE

enum { SCRIPT_TEXT_MAX_LENGTH = 100 };

struct CStoredLine {
  CVector vecInf;
  CVector vecSup;
  uint32 color1;
  uint32 color2;
};

enum { CLEANUP_UNUSED = 0, CLEANUP_CAR, CLEANUP_CHAR, CLEANUP_OBJECT };

struct cleanup_entity_struct {
  uint8 type;
  int32 id;
};

enum { MAX_CLEANUP = 50 };

class CMissionCleanup {
public:
  cleanup_entity_struct m_sEntities[MAX_CLEANUP];
  uint8 m_nCount;

  CMissionCleanup();

  void Init();
  cleanup_entity_struct *FindFree();
  void AddEntityToList(int32, uint8);
  void RemoveEntityFromList(int32, uint8);
  void ReleaseEntities();
  void EndEngine();
  void Process();
  void CheckIfCollisionHasLoadedForMissionObjects();
};

// src/script/LuaMissions.cpp: a mission entity appeared or was released, so
// scripts/core/missions.lua can keep the running mission's own list.
void LuaMissionEntity(int32 handle, uint8 type, bool added);

// src/script/LuaMessages.cpp: a new tick, which text.lua answers with "the text
// lines are per frame" or not.
bool LuaTextTick(void);

// src/script/LuaVehicles.cpp: one step for the two stateful car checks, whose
// lists and timers are scripts/core/vehiclechecks.lua's (CTheScripts::Process).
void LuaVehicleChecksTick(void);

struct tCollectiveData {
  int32 colIndex;
  int32 pedIndex;
};

enum { USED_OBJECT_NAME_LENGTH = 24 };

struct tUsedObject {
  char name[USED_OBJECT_NAME_LENGTH];
  int32 index;
};

struct tBuildingSwap {
  CBuilding *m_pBuilding;
  int32 m_nNewModel;
  int32 m_nOldModel;
};

enum {
#ifdef PS2
  SIZE_MAIN_SCRIPT = 205512,
#else
  SIZE_MAIN_SCRIPT = 225512,
#endif
  SIZE_MISSION_SCRIPT = 35000,
  SIZE_SCRIPT_SPACE = SIZE_MAIN_SCRIPT + SIZE_MISSION_SCRIPT
};

enum {
  MAX_NUM_SCRIPT_SRPITES = 16,
  MAX_NUM_USED_OBJECTS = 220,
  MAX_NUM_MISSION_SCRIPTS = 120,
  MAX_NUM_BUILDING_SWAPS = 25,
  MAX_NUM_INVISIBILITY_SETTINGS = 20,
  MAX_NUM_STORED_LINES = 1024
};

class CTheScripts {
public:
  static uint8 ScriptSpace[SIZE_SCRIPT_SPACE];
  static CSprite2d ScriptSprites[MAX_NUM_SCRIPT_SRPITES];
  static tUsedObject UsedObjectArray[MAX_NUM_USED_OBJECTS];
  static int32 MultiScriptArray[MAX_NUM_MISSION_SCRIPTS];
  static tBuildingSwap BuildingSwapArray[MAX_NUM_BUILDING_SWAPS];
  static CEntity *InvisibilitySettingArray[MAX_NUM_INVISIBILITY_SETTINGS];
  static CStoredLine aStoredLines[MAX_NUM_STORED_LINES];
  static bool DbgFlag;
  static uint32 OnAMissionFlag;
  static CMissionCleanup MissionCleanUp;
  static int32 StoreVehicleIndex;
  static bool StoreVehicleWasRandom;
  static int32 LastRandomPedId;
  static uint16 NumberOfUsedObjects;
  static bool bUsingAMultiScriptFile;
  static uint16 NumberOfMissionScripts;
  static uint32 LargestMissionScriptSize;
  static uint32 MainScriptSize;
  static uint8 FailCurrentMission;
  static uint16 NumScriptDebugLines;
  static uint16 CommandsExecuted;
  static uint16 ScriptsUpdated;
  static uint32 LastMissionPassedTime;
  static uint16 NumberOfExclusiveMissionScripts;
#if (defined GTA_PC && !defined GTAVC_JP_PATCH || defined GTA_XBOX ||          \
     defined SUPPORT_XBOX_SCRIPT || defined GTA_MOBILE ||                      \
     defined SUPPORT_MOBILE_SCRIPT)
#define CARDS_IN_SUIT (13)
#define NUM_SUITS (4)
#define MAX_DECKS (6)
#define CARDS_IN_DECK (CARDS_IN_SUIT * NUM_SUITS)
#define CARDS_IN_STACK (CARDS_IN_DECK * MAX_DECKS)
  static int16 CardStack[CARDS_IN_STACK];
  static int16 CardStackPosition;
#endif
  static bool bPlayerIsInTheStatium;
  static uint8 RiotIntensity;
  static bool bPlayerHasMetDebbieHarry;

  static void Init();
  static void Process();

  static bool IsPlayerOnAMission();
  // The Lua side owns the flag now: a mission sets it while it runs.
  static void SetPlayerOnAMission(bool on);
  static void ClearSpaceForMissionEntity(const CVector &, CEntity *);

  static void UndoBuildingSwaps();
  static void UndoEntityInvisibilitySettings();

  static void ScriptDebugLine3D(float x1, float y1, float z1, float x2,
                                float y2, float z2, uint32 col, uint32 col2);
  static void RenderTheScriptDebugLines();

  static void SaveAllScripts(uint8 *, uint32 *);
  static void LoadAllScripts(uint8 *, uint32);

  static bool IsDebugOn() { return DbgFlag; };
  static void InvertDebugFlag() { DbgFlag = !DbgFlag; }

  // The int32 a command keeps a running number in, named by its byte offset
  // in the variable space (an onscreen clock, the "on a mission" flag).
  static int32 *VariableSlot(int32 offset) {
    assert(offset >= 8 && offset < CTheScripts::VariableSpaceSize());
    return (int32 *)&ScriptSpace[offset];
  }

  // The text key a command was called with, kept as the eight characters the
  // old script space held. A command that takes a key is called by name from
  // Lua, so the key is handed over separately from its numbers.
  static const char *s_textKey;
  static void SetTextKey(const char *key) { s_textKey = key; }
  static void ReadTextLabelFromScript(char *buf) {
    strncpy(buf, s_textKey ? s_textKey : "", KEY_LENGTH_IN_SCRIPT);
    buf[KEY_LENGTH_IN_SCRIPT - 1] = '\0';
  }
  static wchar *GetTextByKeyFromScript() {
    return TheText.Get(s_textKey ? s_textKey : "");
  }
  // The size of the variable space, from the four bytes of main.scm's header
  // that hold it.
  static int32 VariableSpaceSize() {
    return ScriptSpace[6] << 24 | ScriptSpace[5] << 16 | ScriptSpace[4] << 8 |
           ScriptSpace[3];
  }
  // Reading main.scm's header, which is what the script space holds now: the
  // used-object table and the mission script offsets are parsed out of it.
  static int32 Read4BytesFromScript(uint32 *pOffset) {
    int32 retval = ScriptSpace[*pOffset + 3] << 24 |
                   ScriptSpace[*pOffset + 2] << 16 |
                   ScriptSpace[*pOffset + 1] << 8 | ScriptSpace[*pOffset];
    *pOffset += 4;
    return retval;
  }
  static int16 Read2BytesFromScript(uint32 *pOffset) {
    int16 retval = ScriptSpace[*pOffset + 1] << 8 | ScriptSpace[*pOffset];
    *pOffset += 2;
    return retval;
  }

  static void CleanUpThisVehicle(CVehicle *);
  static void CleanUpThisPed(CPed *);
  static void CleanUpThisObject(CObject *);

  static bool IsPedStopped(CPed *);
  static bool IsPlayerStopped(CPlayerInfo *);
  static bool IsVehicleStopped(CVehicle *);

  static void ReadObjectNamesFromScript();
  static void UpdateObjectIndices();
  static void ReadMultiScriptFileOffsetsFromScript();
  static void DrawScriptSpheres();
  static void DrawScriptText(bool beforeFade);
  static void DrawScriptRects(bool beforeFade);
  static void HighlightImportantArea(uint32, float, float, float, float, float);
  static void HighlightImportantAngledArea(uint32, float, float, float, float,
                                           float, float, float, float, float);
  static void DrawDebugSquare(float, float, float, float);
  static void DrawDebugAngledSquare(float, float, float, float, float, float,
                                    float, float);
  static void DrawDebugCube(float, float, float, float, float, float);
  static void DrawDebugAngledCube(float, float, float, float, float, float,
                                  float, float, float, float);

  static void AddToInvisibilitySwapArray(CEntity *, bool);
  static void AddToBuildingSwapArray(CBuilding *, int32, int32);

  static void RemoveScriptTextureDictionary();

public:
  static void RemoveThisPed(CPed *pPed);

  static uint32 &GetLastMissionPassedTime() { return LastMissionPassedTime; }

#ifdef USE_MISSION_REPLAY_OVERRIDE_FOR_NON_MOBILE_SCRIPT
  static bool MissionSupportsMissionReplay(int index) {
    return index >= 3 && index <= 35 || index >= 51 && index <= 65 ||
           index >= 67 && index <= 74 || index >= 83 && index <= 87;
  }
#endif

#ifdef USE_ADVANCED_SCRIPT_DEBUG_OUTPUT
  static void LogAfterScriptInitializing();
  static void LogBeforeScriptProcessing();
  static void LogAfterScriptProcessing();
#endif
};

#ifdef MISSION_REPLAY
extern int AllowMissionReplay;
extern uint32 WaitForMissionActivate;
extern uint32 WaitForSave;
extern uint32 MissionStartTime;
extern int missionRetryScriptIndex;
extern bool doingMissionRetry;
extern bool gbTryingPorn4Again;
extern int IsInAmmunation;
extern int MissionSkipLevel;

#ifdef USE_MISSION_REPLAY_OVERRIDE_FOR_NON_MOBILE_SCRIPT
extern bool UsingMobileScript;
extern bool AlreadySavedGame;
#endif

uint32 AddExtraDeathDelay();
void RetryMission(int, int unk = 0);

enum {
  MISSION_RETRY_TYPE_SUGGEST_TO_PLAYER = 0,
  MISSION_RETRY_TYPE_1,
  MISSION_RETRY_TYPE_BEGIN_RESTARTING
};

enum {
  MISSION_RETRY_STAGE_NORMAL = 0,
  MISSION_RETRY_STAGE_WAIT_FOR_SCRIPT_TO_TERMINATE,
  MISSION_RETRY_STAGE_START_PROCESSING,
  MISSION_RETRY_STAGE_WAIT_FOR_DELAY,
  MISSION_RETRY_STAGE_WAIT_FOR_MENU,
  MISSION_RETRY_STAGE_WAIT_FOR_USER,
  MISSION_RETRY_STAGE_START_RESTARTING,
  MISSION_RETRY_STAGE_WAIT_FOR_TIMER_AFTER_RESTART,
};
#endif

#endif // __GTA_SCRIPT_H__
