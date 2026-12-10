#define WITHWINDOWS
#include "common.h"
#include "crossplatform.h"

#include "DMAudio.h"
#include "Game.h"
#include "GenericGameStorage.h"
#include "LuaSave.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Script.h"
#include "ScriptManager.h"
#include "Stats.h"
#include "Streaming.h"
#include "Timer.h"

int CheckSum;
wchar SlotFileName[SLOT_COUNT][260];
wchar SlotSaveDate[SLOT_COUNT][70];
int Slots[SLOT_COUNT];

bool b_FoundRecentSavedGameWantToLoad;
bool JustLoadedDontFadeInYet;
bool StillToFadeOut;
uint32 TimeStartedCountingForFade;
uint32 TimeToStayFadedBeforeFadeOut = 1750;

int32 RadioStationPosition[NUM_RADIOS];

void InitRadioStationPositionList() {
  for (int i = 0; i < NUM_RADIOS; i++)
    RadioStationPosition[i] = -1;
}

int32 GetSavedRadioStationPosition(int32 station) {
  return RadioStationPosition[station];
}

// The slot a load of a Lua save is waiting for, and where the read happens: the
// save is the state of the world, so it can only be put back into a game that
// has one. -1 when no load is waiting.
static int32 DeferredSaveSlot = -1;

void DeferNewFormatLoad(int32 slot) { DeferredSaveSlot = slot; }

bool ReadDeferredSaveLoad(void) {
  if (DeferredSaveSlot < 0)
    return false;

  // the story builds the world, and it may not have made the player in the
  // frame the load reached: the next frame tries again
  CPed *ped = FindPlayerPed();
  if (ped == nil)
    return false;

  int32 slot = DeferredSaveSlot;
  DeferredSaveSlot = -1;

  if (!LuaSaveCall("read", slot))
    return false;

  // The world that was streamed in is the one the story starts in, not where
  // the save put the player: load the scene around him again before the next
  // frame draws it.
  CStreaming::LoadSceneCollision(ped->GetPosition());
  CStreaming::LoadScene(ped->GetPosition());
  DMAudio.ResetTimers(CTimer::GetTimeInMilliseconds());
  return true;
}

bool CheckSlotDataValid(int32 slot) {
  PcSaveHelper.nErrorCode = SAVESTATUS_SUCCESSFUL;

  // A slot holds a save when it has the header the list reads. A save of an
  // older build (GTAVCsf*.b) has no such header: it is not listed, and there
  // is nothing left that could load it.
  LuaSaveInfo info;
  if (LuaSaveHeader(CScriptManager::SelectedStory(), slot + 1, &info)) {
    CStreaming::DeleteAllRwObjects();
    return true;
  }

  PcSaveHelper.nErrorCode = SAVESTATUS_ERR_DATA_INVALID;
  return false;
}

wchar *GetSavedGameDateAndTime(int32 slot) { return SlotSaveDate[slot]; }

wchar *GetNameOfSavedGame(int32 slot) { return SlotFileName[slot]; }

#ifdef MISSION_REPLAY

void DisplaySaveResult(int unk, char *name) {}

bool SaveGameForPause(int type) {
  if (AllowMissionReplay != MISSION_RETRY_STAGE_NORMAL &&
      AllowMissionReplay != MISSION_RETRY_STAGE_WAIT_FOR_TIMER_AFTER_RESTART) {
    LOGW(LOGCAT_DEFAULT, "SaveGameForPause failed during AllowMissionReplay %d",
          AllowMissionReplay);
    return false;
  }
  if (type != SAVE_TYPE_QUICKSAVE_FOR_MISSION_REPLAY &&
      WaitForSave > CTimer::GetTimeInMilliseconds()) {
    LOGW(LOGCAT_DEFAULT, "SaveGameForPause failed WaitForSave");
    return false;
  }
  WaitForSave = 0;
  if (gGameState != GS_PLAYING_GAME ||
      (CTheScripts::IsPlayerOnAMission() &&
       type != SAVE_TYPE_QUICKSAVE_FOR_SCRIPT_ON_A_MISSION)) {
    DisplaySaveResult(3, CStats::LastMissionPassedName);
    return false;
  }
  debug("SaveGameForPause ******************************** %s doSave %d",
        CStats::LastMissionPassedName, !CTheScripts::IsPlayerOnAMission());
  MissionStartTime = 0;
  // The mission-replay quicksave is a save like any other, only not one the
  // menu lists: slot 0, saves/<story>-quicksave.vsav. A retry reads it back
  // the same way a load reads its slot.
  bool saved = LuaSaveCall("write", LUA_QUICKSAVE_SLOT);
  DisplaySaveResult(saved ? SAVESTATUS_SUCCESSFUL : SAVESTATUS_ERR_SAVE_CREATE,
                    CStats::LastMissionPassedName);
  return saved;
}
#endif
