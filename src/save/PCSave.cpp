#define WITHWINDOWS
#include "common.h"
#include "crossplatform.h"

#include "FileMgr.h"
#include "Font.h"
#ifdef MORE_LANGUAGES
#include "Game.h"
#endif
#include "GenericGameStorage.h"
#include "Messages.h"
#include "PCSave.h"
#include "LuaSave.h"
#include "PlayerInfo.h"
#include "ScriptManager.h"
#include "Text.h"

const char* _psGetUserFilesFolder();

C_PcSave PcSaveHelper;

void
C_PcSave::SetSaveDirectory(const char *path)
{
#if defined ANDROID || defined __APPLE__
	sprintf(DefaultPCSaveFileName, "%s/%s", path, "GTAVCsf");
#if defined ANDROID
    debug("SetSaveDirectory: %s", DefaultPCSaveFileName);
#endif
#else
    sprintf(DefaultPCSaveFileName, "%s\\%s", path, "GTAVCsf");
#endif
}

bool
C_PcSave::DeleteSlot(int32 slot)
{
	PcSaveHelper.nErrorCode = SAVESTATUS_SUCCESSFUL;
	LuaSaveCall("remove", slot + 1);
	SlotSaveDate[slot][0] = '\0';
	SlotFileName[slot][0] = '\0';
	Slots[slot] = SLOT_EMPTY;
	return true;
}

int8
C_PcSave::SaveSlot(int32 slot)
{
	PcSaveHelper.nErrorCode = SAVESTATUS_SUCCESSFUL;
	// the save is the state of the world, so there has to be one to write: the
	// page is also reachable before a game is loaded, where there is no player
	// and nothing the save module could ask about
	if(FindPlayerPed() == nil){
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_SAVE_CREATE;
		return 2;
	}
	// the save is the Lua game state, written by scripts/core/save.lua into
	// <story>-slot<N>.vsav; the menu only asks for it
	if(!LuaSaveCall("write", slot + 1)){
		PcSaveHelper.nErrorCode = SAVESTATUS_ERR_SAVE_CREATE;
		return 2;
	}
	return 0;
}

bool
C_PcSave::PcClassSaveRoutine(int32 file, uint8 *data, uint32 size)
{
	CFileMgr::Write(file, (const char*)&size, sizeof(size));
	if (CFileMgr::GetErrorReadWrite(file)) {
		nErrorCode = SAVESTATUS_ERR_SAVE_WRITE;
		strncpy(SaveFileNameJustSaved, ValidSaveName, sizeof(ValidSaveName) - 1);
		return false;
	}

	CFileMgr::Write(file, (const char*)data, align4bytes(size));
	CheckSum += (uint8) size;
	CheckSum += (uint8) (size >> 8);
	CheckSum += (uint8) (size >> 16);
	CheckSum += (uint8) (size >> 24);
	for (int i = 0; i < align4bytes(size); i++) {
		CheckSum += *data++;
	}
	if (CFileMgr::GetErrorReadWrite(file)) {
		nErrorCode = SAVESTATUS_ERR_SAVE_WRITE;
		strncpy(SaveFileNameJustSaved, ValidSaveName, sizeof(ValidSaveName) - 1);
		return false;
	}

	return true;
}

void
C_PcSave::PopulateSlotInfo(const char *story)
{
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

		static const char *months[] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
		                                "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };
		const char *month = info.month >= 1 && info.month <= 12 ? months[info.month - 1] : "???";
		char date[70];
		sprintf(date, "%02d %s %04d %02d:%02d", info.day, month, info.year, info.hour, info.minute);
		AsciiToUnicode(date, SlotSaveDate[i]);
	}
}
