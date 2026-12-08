#ifndef __GTA_GENERICGAMESTORAGE_H__
#define __GTA_GENERICGAMESTORAGE_H__

#include "Game.h"
#include "PCSave.h"

#define SLOT_COUNT (100)

// The saves themselves are Lua's (src/script/LuaSave.cpp): a save is the state
// of the world, not the world itself, so the engine only lists the slots here
// and defers the load of the one the player picked.
void InitRadioStationPositionList();
int32 GetSavedRadioStationPosition(int32 station);
bool CheckSlotDataValid(int32 slot);
wchar *GetSavedGameDateAndTime(int32 slot);
wchar *GetNameOfSavedGame(int32 slot);

// A load of a save is deferred: the game restarts into the story, which builds
// the world, and the save is read once there is a player to put it back into.
// The slot is the one the save has in Lua: 1..100 for the listed slots, and
// LUA_QUICKSAVE_SLOT for the mission-replay quicksave.
void DeferNewFormatLoad(int32 slot);

// Reads the save a load is waiting for, once the player exists. False while
// there is nothing waiting or the story has not made the player yet, so it is
// called again on the next frame.
bool ReadDeferredSaveLoad(void);

extern wchar SlotFileName[SLOT_COUNT][260];
extern wchar SlotSaveDate[SLOT_COUNT][70];
extern int CheckSum;
extern int Slots[SLOT_COUNT];

extern bool b_FoundRecentSavedGameWantToLoad;
extern bool JustLoadedDontFadeInYet;
extern bool StillToFadeOut;
extern uint32 TimeStartedCountingForFade;
extern uint32 TimeToStayFadedBeforeFadeOut;

const char TopLineEmptyFile[] = "THIS FILE IS NOT VALID YET";

#ifdef MISSION_REPLAY

bool SaveGameForPause(int);

enum {
  SAVE_TYPE_NORMAL,
  SAVE_TYPE_QUICKSAVE,
  SAVE_TYPE_2,
  SAVE_TYPE_QUICKSAVE_FOR_MISSION_REPLAY,
  SAVE_TYPE_QUICKSAVE_FOR_SCRIPT,
  SAVE_TYPE_QUICKSAVE_FOR_SCRIPT_ON_A_MISSION
};

#endif

#endif // __GTA_GENERICGAMESTORAGE_H__
