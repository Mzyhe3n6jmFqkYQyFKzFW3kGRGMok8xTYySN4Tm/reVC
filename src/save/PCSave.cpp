#define WITHWINDOWS
#include "common.h"
#include "crossplatform.h"

#include "Font.h"
#ifdef MORE_LANGUAGES
#include "Game.h"
#endif
#include "GenericGameStorage.h"
#include "LuaSave.h"
#include "Messages.h"
#include "PCSave.h"
#include "PlayerInfo.h"
#include "ScriptManager.h"
#include "Text.h"

C_PcSave PcSaveHelper;

bool C_PcSave::DeleteSlot(int32 slot) {
  PcSaveHelper.nErrorCode = SAVESTATUS_SUCCESSFUL;
  LuaSaveCall("remove", slot + 1);
  SlotSaveDate[slot][0] = '\0';
  SlotFileName[slot][0] = '\0';
  Slots[slot] = SLOT_EMPTY;
  return true;
}

int8 C_PcSave::SaveSlot(int32 slot) {
  PcSaveHelper.nErrorCode = SAVESTATUS_SUCCESSFUL;
  // the save is the state of the world, so there has to be one to write: the
  // page is also reachable before a game is loaded, where there is no player
  // and nothing the save module could ask about
  if (FindPlayerPed() == nil) {
    PcSaveHelper.nErrorCode = SAVESTATUS_ERR_SAVE_CREATE;
    return 2;
  }
  // the save is the Lua game state, written by scripts/core/save.lua into
  // <story>-slot<N>.vsav; the menu only asks for it
  if (!LuaSaveCall("write", slot + 1)) {
    PcSaveHelper.nErrorCode = SAVESTATUS_ERR_SAVE_CREATE;
    return 2;
  }
  return 0;
}

void C_PcSave::PopulateSlotInfo(const char *story) {
  if (story == nil || story[0] == '\0')
    story = CScriptManager::SelectedStory();
  for (int i = 0; i < SLOT_COUNT; i++) {
    Slots[i] = SLOT_EMPTY;
    SlotFileName[i][0] = '\0';
    SlotSaveDate[i][0] = '\0';

    LuaSaveInfo info;
    if (!LuaSaveHeader(story, i + 1, &info))
      continue;

    Slots[i] = SLOT_OK;
    AsciiToUnicode(info.mission, SlotFileName[i]);

    static const char *months[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                   "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    const char *month =
        info.month >= 1 && info.month <= 12 ? months[info.month - 1] : "???";
    char date[70];
    sprintf(date, "%02d %s %04d %02d:%02d", info.day, month, info.year,
            info.hour, info.minute);
    AsciiToUnicode(date, SlotSaveDate[i]);
  }
}
