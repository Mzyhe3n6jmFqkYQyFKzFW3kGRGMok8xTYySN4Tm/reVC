#include "common.h"

#ifdef TESTBRIDGE

#include "FileMgr.h"
#include "Frontend.h"
#include "World.h"
#include "PlayerInfo.h"
#include "Pools.h"
#include "ModLoader.h"
#include "Streaming.h"
#include "Timer.h"
#include "main.h"
#include "templates.h"
#include "Script.h"
#include "testbridge.h"

extern float FramesPerSecond;

#include <stdio.h>

bool RwGrabScreen(RwCamera *camera, RwChar *filename);

// A file the harness writes and this reads, once per frame. Driving the game
// through its own functions is a good deal more reliable than sending it
// keystrokes: a synthetic key can be swallowed by the window, and the menu it
// lands in may be the wrong one.
//
//   <root>/opencode-cmd.txt   one command per line, deleted after it is read
//   <root>/opencode-state.json   written by "state"
//   <root>/opencode-shot.png     written by "shot"
//
// Off unless [Debug] TestBridge = 1 in revc.toml.

static bool s_enabled;
static bool s_initDone;
static char s_shotName[64];

// The settings file is read by re3.cpp; this is the same parser the rest of the
// engine asks for its settings.
bool ReadSettingFromFile(const char *file, const char *cat, const char *key, uint32 *out);

static void
Init(void)
{
	if(s_initDone)
		return;
	s_initDone = true;

	uint32 on = 0;
	if(ReadSettingFromFile("revc.toml", "Debug", "TestBridge", &on))
		s_enabled = on != 0;
	if(s_enabled)
		debug("testbridge: watching for %sopencode-cmd.txt\n", CFileMgr::GetRootDirName());
}

static void
WriteState(void)
{
	char path[FILEMGR_PATH_SIZE];
	snprintf(path, sizeof(path), "%sopencode-state.json", CFileMgr::GetRootDirName());

	FILE *f = fopen(path, "w");
	if(f == nil)
		return;

	const size_t MB = 1024 * 1024;
	CPed *ped = FindPlayerPed();
	CPlayerInfo &player = CWorld::Players[CWorld::PlayerInFocus];

	fprintf(f, "{\n");
	fprintf(f, "  \"fps\": %.1f,\n", FramesPerSecond);
	fprintf(f, "  \"frameMs\": %.1f,\n", CTimer::GetFrameDelta() * 1000.0f);
	fprintf(f, "  \"paused\": %s,\n", CTimer::GetIsPaused() ? "true" : "false");
	fprintf(f, "  \"menu\": %s,\n", FrontEndMenuManager.m_bMenuActive ? "true" : "false");
	fprintf(f, "  \"gameLoaded\": %s,\n", CPools::GetPtrNodePool() != nil ? "true" : "false");
	fprintf(f, "  \"pools\": {\"buildings\": %d, \"dummies\": %d, \"objects\": %d, \"peds\": %d, \"vehicles\": %d},\n",
	        CPools::GetPtrNodePool() ? CPools::GetBuildingPool()->GetNoOfUsedSpaces() : 0,
	        CPools::GetPtrNodePool() ? CPools::GetDummyPool()->GetNoOfUsedSpaces() : 0,
	        CPools::GetPtrNodePool() ? CPools::GetObjectPool()->GetNoOfUsedSpaces() : 0,
	        CPools::GetPtrNodePool() ? CPools::GetPedPool()->GetNoOfUsedSpaces() : 0,
	        CPools::GetPtrNodePool() ? CPools::GetVehiclePool()->GetNoOfUsedSpaces() : 0);
	fprintf(f, "  \"memory\": {\"budgetMB\": %u, \"totalMB\": %u, \"poolsMB\": %u, \"rwMB\": %u, \"streamMB\": %u},\n",
	        (uint32)(PoolBudgetUsed() / MB), (uint32)(PoolBudgetTotal() / MB),
	        (uint32)((PoolBudgetUsed() - PoolBudgetRwUsed()) / MB),
	        (uint32)(PoolBudgetRwUsed() / MB), (uint32)(CStreaming::ms_memoryUsed / MB));

	if(ped){
		CVector pos = ped->GetPosition();
		fprintf(f, "  \"player\": {\"x\": %.1f, \"y\": %.1f, \"z\": %.1f, \"health\": %.0f, \"armour\": %.0f, \"inVehicle\": %s},\n",
		        pos.x, pos.y, pos.z, ped->m_fHealth, ped->m_fArmour, ped->bInVehicle ? "true" : "false");
	}else
		fprintf(f, "  \"player\": null,\n");
	(void)player;

	fprintf(f, "  \"mods\": [");
	for(int i = 0; i < CModLoader::GetModCount(); i++)
		fprintf(f, "%s{\"name\": \"%s\", \"on\": %s}", i ? ", " : "",
		        CModLoader::GetModName(i), CModLoader::GetModEnabled(i) ? "true" : "false");
	fprintf(f, "]\n}\n");

	fclose(f);
	debug("testbridge: state written\n");
}

static int
FindMod(const char *name)
{
	for(int i = 0; i < CModLoader::GetModCount(); i++)
		if(strcmp(CModLoader::GetModName(i), name) == 0)
			return i;
	return -1;
}

static void
RunCommand(char *line)
{
	// trim
	while(*line == ' ' || *line == '\t')
		line++;
	size_t len = strlen(line);
	while(len > 0 && (line[len-1] == '\n' || line[len-1] == '\r' || line[len-1] == ' '))
		line[--len] = '\0';
	if(len == 0 || line[0] == '#')
		return;

	debug("testbridge: %s\n", line);

	if(strcmp(line, "state") == 0){
		WriteState();
	}else if(strncmp(line, "shot", 4) == 0){
		strncpy(s_shotName, "opencode-shot.png", sizeof(s_shotName) - 1);
		s_shotName[sizeof(s_shotName) - 1] = '\0';
	}else if(strncmp(line, "reload ", 7) == 0){
		const char *what = line + 7;
		if(strcmp(what, "level") == 0){
			CModLoader::Reload();
			if(CPools::GetPtrNodePool())
				CModLoader::RequestLevelReload();
		}else if(strcmp(what, "mods") == 0){
			CModLoader::Reload();
		}else if(strcmp(what, "restart") == 0){
			CModLoader::Reload();
			if(CPools::GetPtrNodePool()){
				FrontEndMenuManager.m_bMenuActive = false;
				CTimer::EndUserPause();
				FrontEndMenuManager.m_bWantToRestart = true;
			}
		}
	}else if(strncmp(line, "mod ", 4) == 0){
		char name[64], state[16];
		if(sscanf(line + 4, "%63s %15s", name, state) == 2){
			int index = FindMod(name);
			if(index < 0){
				// allow the index too
				index = atoi(name);
				if(index < 0 || index >= CModLoader::GetModCount())
					index = -1;
			}
			if(index >= 0){
				CModLoader::SetModEnabled(index, strcmp(state, "on") == 0);
				debug("testbridge: mod %s -> %s\n", CModLoader::GetModName(index), state);
			}else
				debug("testbridge: no mod called %s\n", name);
		}
	}else if(strncmp(line, "tp ", 3) == 0){
		float x, y, z;
		if(sscanf(line + 3, "%f %f %f", &x, &y, &z) == 3){
			CPed *ped = FindPlayerPed();
			if(ped)
				ped->Teleport(CVector(x, y, z));
		}
	}else if(strcmp(line, "freemode") == 0){
		// the R key on the start menu: load data/freeroam_miami.scm instead of
		// main.scm, so the game comes up in free play without the intro
		CTheScripts::ScriptToLoad = 1;
		FrontEndMenuManager.m_bMenuActive = false;
		CTimer::EndUserPause();
		FrontEndMenuManager.m_bWantToRestart = true;
	}else if(strcmp(line, "start") == 0){
		CTheScripts::ScriptToLoad = 0;
		// the same thing NEW GAME does: the frontend asks to be shut down and
		// the skeleton leaves its loop and starts the game
		FrontEndMenuManager.m_bMenuActive = false;
		CTimer::EndUserPause();
		FrontEndMenuManager.m_bWantToRestart = true;
	}else if(strcmp(line, "quit") == 0){
		RsGlobal.quit = true;
	}else if(strcmp(line, "help") == 0){
		debug("testbridge: state | shot | start | freemode | reload mods|level|restart | mod <name> on|off | tp x y z | quit\n");
	}else{
		debug("testbridge: unknown command\n");
	}
}

void
TestBridgeProcess(void)
{
	Init();
	if(!s_enabled)
		return;

	char path[FILEMGR_PATH_SIZE];
	snprintf(path, sizeof(path), "%sopencode-cmd.txt", CFileMgr::GetRootDirName());

	FILE *f = fopen(path, "r");
	if(f == nil)
		return;

	char line[256];
	while(fgets(line, sizeof(line), f))
		RunCommand(line);
	fclose(f);

	// the command file is the harness's outbox; deleting it is the ack
	remove(path);
}

void
TestBridgeEndOfFrame(void)
{
	if(!s_enabled || s_shotName[0] == '\0')
		return;
	RwGrabScreen(Scene.camera, s_shotName);
	debug("testbridge: %s written\n", s_shotName);
	s_shotName[0] = '\0';
}

#endif
