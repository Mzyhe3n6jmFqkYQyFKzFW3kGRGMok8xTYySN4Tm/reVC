#include "common.h"
#include "ModelRegistry.h"
#include "LuaVM.h"
#include "ScriptManager.h"
#include "ScriptThreads.h"
#include "luaconsole.h"

#ifdef TESTBRIDGE

#include "FileMgr.h"
#include "Frontend.h"
#include "Game.h"
#include "World.h"
#include "PlayerInfo.h"
#include "Pools.h"
#include "ModLoader.h"
#include "CarCtrl.h"
#include "IniFile.h"
#include "Population.h"
#include "Streaming.h"
#include "Zones.h"
#include "Timer.h"
#include "main.h"
#include "templates.h"
#include "Script.h"
#include "Ped.h"
#include "Vehicle.h"
#include "Automobile.h"
#include "Bike.h"
#include "Boat.h"
#include "ModelInfo.h"
#include "Clock.h"
#include "Weather.h"
#include "PlayerPed.h"
#include "Text.h"
#include "Pad.h"
#include "GenericGameStorage.h"
#include "crossplatform.h"

#include "testbridge.h"
#include "../skel/win/crashdump.h"

extern float FramesPerSecond;

#include <stdio.h>
#include <stdarg.h>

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
static bool s_vehicleTrace;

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
	// The frontend fades and draws itself; the counters say whether it is
	// actually visible, which is what a black screen is usually about.
	fprintf(f, "  \"frontend\": {\"screen\": %d, \"option\": %d, \"firstStart\": %d, \"fadeAlpha\": %d, \"sprites\": %s, \"changing\": %s, \"allowNavigation\": %s, \"gameNotLoaded\": %s},\n",
	        FrontEndMenuManager.m_nCurrScreen, FrontEndMenuManager.m_nCurrOption,
	        FrontEndMenuManager.m_firstStartCounter, FrontEndMenuManager.m_nMenuFadeAlpha,
	        FrontEndMenuManager.m_bSpritesLoaded ? "true" : "false",
	        FrontEndMenuManager.bMenuChangeOngoing ? "true" : "false",
	        FrontEndMenuManager.m_AllowNavigation ? "true" : "false",
	        FrontEndMenuManager.m_bGameNotLoaded ? "true" : "false");
	fprintf(f, "  \"gameLoaded\": %s,\n", CPools::GetPtrNodePool() != nil ? "true" : "false");
	// The interior the game thinks it is in, and the scripts still running:
	// "the door did nothing" is usually an area the game never left.
	fprintf(f, "  \"area\": %d,\n", CGame::currArea);
	{
		fprintf(f, "  \"scripts\": [");
		for(int i = 0; i < CScriptThreads::Count(); i++)
			fprintf(f, "%s\"%s\"", i ? ", " : "", CScriptThreads::NameAt(i));
		fprintf(f, "],\n");
	}
	fprintf(f, "  \"pools\": {\"buildings\": %d, \"dummies\": %d, \"objects\": %d, \"peds\": %d, \"vehicles\": %d},\n",
	        CPools::GetPtrNodePool() ? CPools::GetBuildingPool()->GetNoOfUsedSpaces() : 0,
	        CPools::GetPtrNodePool() ? CPools::GetDummyPool()->GetNoOfUsedSpaces() : 0,
	        CPools::GetPtrNodePool() ? CPools::GetObjectPool()->GetNoOfUsedSpaces() : 0,
	        CPools::GetPtrNodePool() ? CPools::GetPedPool()->GetNoOfUsedSpaces() : 0,
	        CPools::GetPtrNodePool() ? CPools::GetVehiclePool()->GetNoOfUsedSpaces() : 0);
	fprintf(f, "  \"memory\": {\"budgetMB\": %u, \"totalMB\": %u, \"poolsMB\": %u, \"heapMB\": %u, \"videoMB\": %u, \"audioMB\": %u, \"streamMB\": %u},\n",
	        (uint32)(PoolBudgetUsed() / MB), (uint32)(PoolBudgetTotal() / MB),
	        (uint32)((PoolBudgetUsed() - PoolBudgetRwUsed() - PoolBudgetVideoUsed() - PoolBudgetAudioUsed()) / MB),
	        (uint32)(PoolBudgetRwUsed() / MB), (uint32)(PoolBudgetVideoUsed() / MB),
	        (uint32)(PoolBudgetAudioUsed() / MB), (uint32)(CStreaming::ms_memoryUsed / MB));
	// The population, because "no pedestrians anywhere" is either the density a
	// script set or the population deciding not to create any. Before a level is
	// loaded the zone table is not there, so only report the multipliers.
	if(CPools::GetPtrNodePool() == nil){
		fprintf(f, "  \"population\": {\"pedDensity\": %.2f, \"carDensity\": %.2f, \"maxPeds\": %d, \"totalPeds\": %d, \"totalMissionPeds\": %d}\n",
		        CPopulation::PedDensityMultiplier, CCarCtrl::CarDensityMultiplier,
		        CPopulation::MaxNumberOfPedsInUse, (int)CPopulation::ms_nTotalPeds,
		        (int)CPopulation::ms_nTotalMissionPeds);
	}else{
		CZoneInfo zoneInfo;
		CVector pos = ped ? ped->GetPosition() : CVector(0.0f, 0.0f, 0.0f);
		CTheZones::GetZoneInfoForTimeOfDay(&pos, &zoneInfo);
		CZone *zone = CTheZones::FindInformationZoneForPosition(&pos);
		fprintf(f, "  \"population\": {\"pedDensity\": %.2f, \"carDensity\": %.2f, \"maxPeds\": %d, \"totalPeds\": %d, \"totalMissionPeds\": %d, "
		           "\"pedNumber\": %.2f, \"roadDensity\": %.2f, \"zonePed\": %d, \"zoneCar\": %d, \"interior\": %s, "
		           "\"zoneName\": \"%s\", \"zoneDay\": %d, \"zoneNight\": %d},\n",
		        CPopulation::PedDensityMultiplier, CCarCtrl::CarDensityMultiplier,
		        CPopulation::MaxNumberOfPedsInUse, (int)CPopulation::ms_nTotalPeds,
		        (int)CPopulation::ms_nTotalMissionPeds,
		        CIniFile::PedNumberMultiplier, player.m_fRoadDensity,
		        (int)zoneInfo.pedDensity, (int)zoneInfo.carDensity,
		        CGame::IsInInterior() ? "true" : "false",
		        zone ? zone->name : "-", zone ? zone->zoneinfoDay : -1, zone ? zone->zoneinfoNight : -1);
	}

	if(ped){
		CVector pos = ped->GetPosition();
		fprintf(f, "  \"player\": {\"x\": %.1f, \"y\": %.1f, \"z\": %.1f, \"health\": %.0f, \"armour\": %.0f, \"inVehicle\": %s},\n",
		        pos.x, pos.y, pos.z, ped->m_fHealth, ped->m_fArmour, ped->bInVehicle ? "true" : "false");
	}else
		fprintf(f, "  \"player\": null,\n");
	(void)player;

	// What the pad and the vehicle say, so a run can tell "the key did not
	// reach the game" from "the car did not move".
	{
		CPad *pad = CPad::GetPad(0);
		CVehicle *veh = ped && ped->bInVehicle ? ped->m_pMyVehicle : nil;
		CVector speed = veh ? veh->GetSpeed() : CVector(0.0f, 0.0f, 0.0f);
		fprintf(f, "  \"input\": {\"controlsDisabled\": %s, \"accelerate\": %d, \"steer\": %d, \"speed\": %.1f, \"mode\": %d, \"cross\": %d, \"tempCross\": %d, \"station\": %d},\n",
		        pad->ArePlayerControlsDisabled() ? "true" : "false",
		        pad->GetAccelerate(), pad->GetSteeringLeftRight(), speed.Magnitude(),
		        pad->GetMode(), pad->NewState.Cross, pad->PCTempKeyState.Cross,
		        veh ? (int)veh->m_nRadioStation : -1);
	}

	// Every vehicle, so a car that sits still says why: no driver, still held
	// for collision, or the status it was left in.
	fprintf(f, "  \"vehicles\": [");
	{
		CVehiclePool *pool = CPools::GetVehiclePool();
		int written = 0;
		for(int i = 0; pool != nil && i < pool->GetSize(); i++){
			CVehicle *v = pool->GetSlot(i);
			if(v == nil)
				continue;
			CVector pos = v->GetPosition();
			CBaseModelInfo *mi = CModelInfo::GetModelInfo(v->GetModelIndex());
			fprintf(f, "%s{\"handle\": %d, \"model\": \"%s\", \"x\": %.1f, \"y\": %.1f, \"z\": %.1f, "
			           "\"speed\": %.1f, \"driver\": %d, \"pedState\": %d, \"static\": %s, \"isStatic\": %s, "
			           "\"status\": %d, \"waypoint\": %d, \"cruise\": %d}",
			        written ? ", " : "", pool->GetIndex(v),
			        mi ? mi->GetModelName() : "?", pos.x, pos.y, pos.z,
			        v->GetSpeed().Magnitude(),
			        v->pDriver ? CPools::GetPedPool()->GetIndex(v->pDriver) : -1,
			        v->pDriver ? (int)v->pDriver->GetPedState() : -1,
			        v->bIsStaticWaitingForCollision ? "true" : "false",
			        v->bIsStatic ? "true" : "false",
			        (int)v->GetStatus(), (int)v->AutoPilot.m_nCarMission,
			        (int)v->AutoPilot.m_nCruiseSpeed);
			written++;
		}
	}
	fprintf(f, "],\n");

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

// A model by name or by id.
static int
FindModel(const char *name)
{
	int id = atoi(name);
	if(id > 0 && id < MODELINFOSIZE && CModelInfo::GetModelInfo(id))
		return id;

	int index = -1;
	if(CModelInfo::GetModelInfo(name, &index))
		return index;
	return -1;
}

// Puts a vehicle under the player. The road side of this is what the script
// opcode does: choose the class from the model, add it to the world, then warp
// the ped in.
static void
SpawnCar(const char *name)
{
	int model = FindModel(name);
	if(model < 0){
		debug("testbridge: no model called %s\n", name);
		return;
	}
	CPed *ped = FindPlayerPed();
	if(ped == nil)
		return;

	CStreaming::RequestModel(model, STREAMFLAGS_DONT_REMOVE);
	CStreaming::LoadAllRequestedModels(false);
	if(!CStreaming::HasModelLoaded(model)){
		debug("testbridge: model %d did not load\n", model);
		return;
	}

	CVector pos = ped->GetPosition();
	float heading = atan2f(-ped->GetForward().x, ped->GetForward().y);

	CVehicle *veh;
	if(CModelInfo::IsBoatModel(model)){
		veh = new CBoat(model, MISSION_VEHICLE);
	}else if(CModelInfo::IsBikeModel(model)){
		veh = new CBike(model, MISSION_VEHICLE);
		((CBike*)veh)->bIsStanding = true;
	}else
		veh = new CAutomobile(model, MISSION_VEHICLE);

	veh->SetPosition(pos);
	veh->SetHeading(heading);
	veh->bIsLocked = false;
	CWorld::Add(veh);
	// WarpPedIntoCar only takes the driver seat when the objective says so;
	// without it the ped sits in a car that has no driver and never moves.
	ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, veh);
	ped->WarpPedIntoCar(veh);
	debug("testbridge: %s spawned at %.1f %.1f %.1f\n", name, pos.x, pos.y, pos.z);
}

// The frontend as text: which page, which row, and what every row says. The
// rows are read from the same screen the frontend draws, and a dynamic row is
// asked for its own text.
static void
MenuDump(void)
{
	int modsPage = -1;
#ifdef CUSTOM_FRONTEND_OPTIONS
	modsPage = MENUPAGE_MODS;
#endif
	debug("testbridge: menu active=%d loaded=%d screen=%d option=%d mods=%d\n",
	      (int)FrontEndMenuManager.m_bMenuActive,
	      (int)!FrontEndMenuManager.m_bGameNotLoaded,
	      FrontEndMenuManager.m_nCurrScreen, FrontEndMenuManager.m_nCurrOption,
	      modsPage);

#ifdef CUSTOM_FRONTEND_OPTIONS
	CMenuScreenCustom &screen = aScreens[FrontEndMenuManager.m_nCurrScreen];
	for(int i = 0; i < NUM_MENUROWS; i++){
		CMenuScreenCustom::CMenuEntry &e = screen.m_aEntries[i];
		if(e.m_Action == MENUACTION_NOTHING)
			break;

		// A dynamic row has two texts: the label on the left, which is the
		// ordinary entry text, and the value the draw function returns for the
		// right. The mods page puts the mod name on the left, so printing only
		// the value lost it.
		char label[96] = "";
		wchar *lw = TheText.Get(e.m_EntryName);
		if(lw != nil)
			strncpy(label, UnicodeToAscii(lw), sizeof(label) - 1);

		char value[96] = "";
		if(e.m_Action == MENUACTION_CFO_DYNAMIC && e.m_CFODynamic && e.m_CFODynamic->drawFunc){
			bool disabled = false;
			wchar *w = e.m_CFODynamic->drawFunc(&disabled, i == FrontEndMenuManager.m_nCurrOption);
			if(w != nil)
				strncpy(value, UnicodeToAscii(w), sizeof(value) - 1);
		}
		debug("testbridge:   %2d  %-18s %-18s  action=%d%s\n", i, label, value, e.m_Action,
		      i == FrontEndMenuManager.m_nCurrOption ? "  <-" : "");
	}
#endif
}

// Held buttons: a command sets one of these, and every frame it is written to
// PCTempKeyState again. That is how the game is driven somewhere without a
// keyboard on the other end - PCTempKeyState is cleared by every UpdatePads, so
// a single press only moves for one frame.
static bool s_holdForward, s_holdLeft, s_holdRight;

static void
ApplyHeldInput(void)
{
	CPad *pad = CPad::GetPad(0);
	if(s_holdForward) pad->PCTempKeyState.Cross = 255;
	if(s_holdLeft) pad->PCTempKeyState.LeftStickX = -32767;
	if(s_holdRight) pad->PCTempKeyState.LeftStickX = 32767;
}

// One frame of a virtual button. CPad::UpdatePads folds PCTempKeyState into
// NewState and clears it again, so the frontend sees a clean just-down and the
// press does not repeat.
static void
MenuKey(const char *name){
	CPad *pad = CPad::GetPad(0);
	if(strcmp(name, "down") == 0) pad->PCTempKeyState.DPadDown = 255;
	else if(strcmp(name, "up") == 0) pad->PCTempKeyState.DPadUp = 255;
	else if(strcmp(name, "left") == 0) pad->PCTempKeyState.DPadLeft = 255;
	else if(strcmp(name, "right") == 0) pad->PCTempKeyState.DPadRight = 255;
	else if(strcmp(name, "select") == 0) pad->PCTempKeyState.Cross = 255;
	else if(strcmp(name, "back") == 0) pad->PCTempKeyState.Circle = 255;
	else if(strcmp(name, "start") == 0) pad->PCTempKeyState.Start = 255;
	else{
		debug("testbridge: no menu key called %s\n", name);
		return;
	}
	debug("testbridge: menu key %s\n", name);
}

// One line per pool: how much is in use, how far the pool has grown, what the
// reserve allows, and how many fully free pages a trim could return right now.
template<typename P>
static void
PrintPool(const char *name, P *pool)
{
	if(pool == nil)
		return;
	debug("pools: %-11s used %6d  size %6d  cap %7d  free pages %d\n",
	      name, pool->GetNoOfUsedSpaces(), pool->GetSize(),
	      pool->GetCapacity(), pool->GetNumFreePages());
}

// Select a story and ask the game to restart into it: the same two steps the
// frontend takes when a new game is started.
static void
StartStory(const char *name)
{
	// A story is a new game, and a new game re-initialises the whole level,
	// which only the frontend state does (the skeleton calls InitialiseGame
	// from there). From inside a running game the restart flag tears the world
	// down but nothing builds it again, and the next rendered frame crashes in
	// the water or the hud. Say so instead of crashing.
	if(gGameState != GS_FRONTEND){
		debug("testbridge: story %s: start a story from the main menu (or use the menu's New Game)\n", name);
		return;
	}
	CScriptManager::SelectStory(name);
	FrontEndMenuManager.m_bMenuActive = false;
	CTimer::EndUserPause();
	FrontEndMenuManager.m_bWantToRestart = true;
	FrontEndMenuManager.m_bWantToRestart = true;
	// in a running game the frame loop only breaks for want-to-load; at the
	// frontend the restart flag is enough, and setting the load flag there
	// cuts the load short
	if(gGameState == GS_PLAYING_GAME)
		FrontEndMenuManager.m_bWantToLoad = true;
	debug("testbridge: story %s\n", name);
}

// One Lua chunk from the harness, as it is: the constant chunks (a loop that
// formats its own output) have `%` in them, and passing one through a printf
// format would read arguments that were never given.
static void
RunScript(const char *chunk)
{
	if(!CLuaVM::RunString(chunk, "bridge", "bridge"))
		debug("testbridge: lua failed: %s\n", chunk);
}

// One Lua chunk from the harness with a printf format, for the things the
// bridge does not name.
static void
RunLua(const char *format, ...)
{
	char chunk[512];
	va_list args;
	va_start(args, format);
	vsnprintf(chunk, sizeof(chunk), format, args);
	va_end(args);
	if(!CLuaVM::RunString(chunk, "bridge", "bridge"))
		debug("testbridge: lua failed: %s\n", chunk);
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
	}else if(strcmp(line, "trace") == 0){
		CScriptThreads::Trace();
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
				if(gGameState == GS_PLAYING_GAME)
					FrontEndMenuManager.m_bWantToLoad = true;
			}
		}
	}else if(strncmp(line, "mod ", 4) == 0){
		// the name can hold spaces ("artemowsk city"), so the state is the last
		// word and everything before it is the name, quoted or not
		char *arg = line + 4;
		char *state = strrchr(arg, ' ');
		if(state != nil){
			*state++ = '\0';
			size_t len = strlen(arg);
			if(len > 1 && arg[0] == '"' && arg[len-1] == '"'){
				arg[len-1] = '\0';
				arg++;
			}
			int index = FindMod(arg);
			if(index < 0){
				// allow the index too
				index = atoi(arg);
				if(index < 0 || index >= CModLoader::GetModCount())
					index = -1;
			}
			if(index >= 0){
				CModLoader::SetModEnabled(index, strcmp(state, "on") == 0);
				debug("testbridge: mod %s -> %s\n", CModLoader::GetModName(index), state);
			}else
				debug("testbridge: no mod called %s\n", arg);
		}
	}else if(strncmp(line, "tp ", 3) == 0){
		float x, y, z, h;
		int n = sscanf(line + 3, "%f %f %f %f", &x, &y, &z, &h);
		if(n >= 3){
			CPed *ped = FindPlayerPed();
			if(ped){
				ped->Teleport(CVector(x, y, z));
				if(n == 4)
					ped->SetHeading(h);
			}
		}
	}else if(strncmp(line, "menu", 4) == 0){
		if(line[4] == '\0'){
			MenuDump();
		}else if(strcmp(line + 5, "open") == 0){
			// The path the game itself takes when the pad asks for the menu:
			// CMenuManager::Process fades in, loads the frontend textures and
			// pauses the game. Forcing m_bMenuActive skipped all of it and drew
			// a black screen with the rows on top.
			FrontEndMenuManager.RequestFrontEndStartUp();
			MenuDump();
		}else if(strcmp(line + 5, "close") == 0){
			FrontEndMenuManager.RequestFrontEndShutDown();
			MenuDump();
		}else if(strncmp(line + 5, "select ", 7) == 0){
			int option = atoi(line + 12);
			if(option >= 0 && option < NUM_MENUROWS)
				FrontEndMenuManager.m_nCurrOption = option;
			MenuDump();
		}else if(strncmp(line + 5, "page ", 5) == 0){
			int page = atoi(line + 10);
			if(page >= 0 && page < MENUPAGES){
				FrontEndMenuManager.m_nCurrScreen = page;
				FrontEndMenuManager.m_nCurrOption = 0;
#ifdef CUSTOM_FRONTEND_OPTIONS
				// Jumping straight to a page skips the switch that lays it out
				if(page == MENUPAGE_STORY_SELECT)
					StoryMenuRefresh();
				else if(page == MENUPAGE_LOAD_STORY_SELECT)
					LoadStoryMenuRefresh();
				else if(page == MENUPAGE_CHOOSE_LOAD_SLOT || page == MENUPAGE_CHOOSE_SAVE_SLOT
					|| page == MENUPAGE_CHOOSE_DELETE_SLOT)
					SlotMenuRefresh();
				else if(page == MENUPAGE_NEW_GAME)
					NewGameMenuRefresh();
#endif
			}
			MenuDump();
		}else if(strncmp(line + 5, "key ", 4) == 0){
			MenuKey(line + 9);
		}else{
			debug("testbridge: menu | menu open | menu close | menu select <n> | menu page <n> | menu key down|up|left|right|select|back|start\n");
		}
	}else if(strncmp(line, "car ", 4) == 0){
		char name[64];
		if(sscanf(line + 4, "%63s", name) == 1)
			SpawnCar(name);
	}else if(strncmp(line, "time ", 5) == 0){
		int h, m;
		if(sscanf(line + 5, "%d %d", &h, &m) == 2)
			CClock::SetGameClock((uint8)h, (uint8)m);
	}else if(strncmp(line, "weather ", 8) == 0){
		CWeather::ForceWeatherNow((int16)atoi(line + 8));
	}else if(strncmp(line, "wanted ", 7) == 0){
		CPlayerPed *pp = (CPlayerPed*)FindPlayerPed();
		if(pp)
			pp->SetWantedLevel(atoi(line + 7));
	}else if(strcmp(line, "freemode") == 0){
		// the R key on the start menu: the freeroam story
		StartStory("freeroam");
	}else if(strcmp(line, "campaign") == 0){
		// the hand-written Vice City story (scripts/story/vice)
		StartStory("vice");
	}else if(strcmp(line, "start") == 0){
		// the same thing NEW GAME does: the main story
		StartStory("main");
	}else if(strncmp(line, "story ", 6) == 0){
		char name[64];
		if(sscanf(line + 6, "%63s", name) == 1)
			StartStory(name);
	}else if(strncmp(line, "save ", 5) == 0){
		int slot = atoi(line + 5);
		RunLua("print(\"testbridge: save %d \" .. tostring(save.write(%d)))", slot, slot);
	}else if(strncmp(line, "load ", 5) == 0){
		// load [story] <slot>: the story the save belongs to, then the restart
		// and the deferred read a normal load does
		char first[64] = {0};
		int slot = -1;
		if(sscanf(line + 5, "%63s %d", first, &slot) == 2){
			CScriptManager::SelectStory(first);
		}else if(sscanf(line + 5, "%d", &slot) == 1){
			// just a slot
		}
		if(slot > 0 && gGameState != GS_FRONTEND){
			// in a running game the pause menu's load is the path that keeps
			// the world: menu open, page 1, Load game, the slot
			debug("testbridge: load %d: use the menu's Load game from inside a game\n", slot);
		}else if(slot > 0){
			DeferNewFormatLoad(slot);
			FrontEndMenuManager.m_bMenuActive = false;
			CTimer::EndUserPause();
			FrontEndMenuManager.m_bWantToRestart = true;
			if(gGameState == GS_PLAYING_GAME)
				FrontEndMenuManager.m_bWantToLoad = true;
			debug("testbridge: load %s slot %d\n", CScriptManager::SelectedStory(), slot);
		}else
			debug("testbridge: load needs a slot (1..100)\n");
	}else if(strcmp(line, "saves") == 0){
		RunScript("for _,v in ipairs(save.slots()) do print(string.format(\"testbridge: slot %d %s %d\", v.slot, v.mission or \"\", v.money)) end");
	}else if(strncmp(line, "give ", 5) == 0){
		int weapon = 0, ammo = 1;
		if(sscanf(line + 5, "%d %d", &weapon, &ammo) >= 1)
			RunLua("cmd.GIVE_WEAPON_TO_PLAYER(0, %d, %d)", weapon, ammo);
	}else if(strncmp(line, "health ", 7) == 0){
		RunLua("game.player():setHealth(%d)", atoi(line + 7));
	}else if(strncmp(line, "armour ", 7) == 0){
		RunLua("game.player():setArmour(%d)", atoi(line + 7));
	}else if(strncmp(line, "hold ", 5) == 0){
		char what[16], state[8];
		if(sscanf(line + 5, "%15s %7s", what, state) == 2){
			bool on = strcmp(state, "on") == 0;
			if(strcmp(what, "forward") == 0) s_holdForward = on;
			else if(strcmp(what, "left") == 0) s_holdLeft = on;
			else if(strcmp(what, "right") == 0) s_holdRight = on;
			else debug("testbridge: no hold called %s\n", what);
			debug("testbridge: hold %s %s\n", what, state);
		}
	}else if(strncmp(line, "cmdtrace", 8) == 0){
		SetOpcodeTrace(strcmp(line + 9, "on") == 0);
		debug("testbridge: cmd trace %s\n", line + 9);
	}else if(strcmp(line, "opcodes") == 0){
		// the table the converter reads, with the numbers this build gives them
		char path[FILEMGR_PATH_SIZE];
		snprintf(path, sizeof(path), "%sopcodes.txt", CFileMgr::GetRootDirName());
		DumpOpcodeTable(path);
	}else if(strcmp(line, "scripts") == 0){
		CScriptManager::Load();
		CScriptManager::Dump();
	}else if(strncmp(line, "console run ", 12) == 0){
		// the same path a typed line takes
		char result[1024];
		int32 handled = CLuaVM::RunCommand(line + 12, result, sizeof(result));
		debug("testbridge: console run handled=%d %s\n", handled,
		      handled < 0 ? result : "");
	}else if(strcmp(line, "console") == 0){
		CLuaConsole::Toggle();
		debug("testbridge: console %s\n", CLuaConsole::IsOpen() ? "open" : "closed");
	}else if(strcmp(line, "threads") == 0){
		CScriptThreads::Dump();
	}else if(strcmp(line, "scripts reload") == 0){
		CScriptManager::ReloadAll();
		CScriptManager::Dump();
	}else if(strncmp(line, "lua ", 4) == 0){
		// the script system, driven from a test without a keyboard
		if(strncmp(line + 4, "run ", 4) == 0){
			bool ok = CLuaVM::RunString(line + 8, "bridge", "bridge");
			debug("testbridge: lua chunk %s\n", ok ? "ok" : "error");
		}else{
			bool ok = CLuaVM::RunFile(line + 4);
			debug("testbridge: lua file %s %s\n", line + 4, ok ? "ok" : "error");
		}
	}else if(strcmp(line, "models") == 0){
		// which slot every definition ended up in, and how many had to move
		CModelRegistry::Dump();
	}else if(strcmp(line, "pools") == 0){
		PrintPool("PtrNode", CPools::GetPtrNodePool());
		PrintPool("EntryInfo", CPools::GetEntryInfoNodePool());
		PrintPool("Ped", CPools::GetPedPool());
		PrintPool("Vehicle", CPools::GetVehiclePool());
		PrintPool("Building", CPools::GetBuildingPool());
		PrintPool("Treadable", CPools::GetTreadablePool());
		PrintPool("Object", CPools::GetObjectPool());
		PrintPool("Dummy", CPools::GetDummyPool());
		PrintPool("AudioScript", CPools::GetAudioScriptObjectPool());
		PrintPool("ColModel", CPools::GetColModelPool());
	}else if(strncmp(line, "wheel ", 6) == 0){
		// put notches into the counter the mouse wheel fills, so both radio
		// directions can be driven from a test without a wheel
		char dir[8];
		int32 count = 1;
		if(sscanf(line + 6, "%7s %d", dir, &count) >= 1){
			if(strcmp(dir, "down") == 0) count = -count;
			else if(strcmp(dir, "up") != 0) count = 0;
			if(count != 0){
				CPad::GetPad(0)->AddMouseWheelNotches(count);
				debug("testbridge: wheel %s %d\n", dir, count < 0 ? -count : count);
			}
		}
	}else if(strcmp(line, "report") == 0){
		// a report of the current state, without crashing the game
		WriteCrashDumpNow("report from the test bridge");
	}else if(strcmp(line, "quit") == 0){
		RsGlobal.quit = true;
	}else if(strncmp(line, "vehtrace ", 9) == 0){
		s_vehicleTrace = strcmp(line + 9, "on") == 0;
		debug("testbridge: vehicle trace %s\n", s_vehicleTrace ? "on" : "off");
	}else if(strcmp(line, "help") == 0){
		debug("testbridge: state | shot | start | freemode | campaign | story <name> | save <slot> | load [story] <slot> | saves | give <weapon> [ammo] | health <n> | armour <n> | reload mods|level|restart | mod <name> on|off | tp x y z [h] | car <model> | time <h> <m> | weather <n> | wanted <n> | hold forward|left|right on|off | wheel up|down [n] | pools | models | lua <file> | lua run <chunk> | scripts | scripts reload | opcodes | threads | console | console run <line> | report | menu [open|close|select n|page n|key k] | vehtrace on|off | quit\n");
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

	ApplyHeldInput();

	// "vehtrace on": once a second, where every vehicle is and what it is
	// doing. A car that never moves is otherwise indistinguishable from one
	// that has not been told where to go.
	{
		static uint32 lastDump;
		uint32 now = CTimer::GetTimeInMilliseconds();
		if(s_vehicleTrace && now - lastDump >= 1000){
			lastDump = now;
			CVehiclePool *pool = CPools::GetVehiclePool();
			for(int i = 0; pool != nil && i < pool->GetSize(); i++){
				CVehicle *v = pool->GetSlot(i);
				if(v == nil)
					continue;
				CVector pos = v->GetPosition();
				CBaseModelInfo *mi = CModelInfo::GetModelInfo(v->GetModelIndex());
				debug("vehicle: %d %s %.1f %.1f %.1f speed %.2f status %d waypoint %d cruise %d driver %d static %d\n",
				      pool->GetIndex(v), mi ? mi->GetModelName() : "?", pos.x, pos.y, pos.z,
				      v->GetSpeed().Magnitude(), (int)v->GetStatus(),
				      (int)v->AutoPilot.m_nCarMission, (int)v->AutoPilot.m_nCruiseSpeed,
				      v->pDriver ? CPools::GetPedPool()->GetIndex(v->pDriver) : -1,
				      v->bIsStaticWaitingForCollision ? 1 : 0);
			}
		}
	}

	char path[FILEMGR_PATH_SIZE];
	snprintf(path, sizeof(path), "%sopencode-cmd.txt", CFileMgr::GetRootDirName());

	// Take the file out of the way before reading it. Reading it and then
	// removing it by name loses a command that is written in between: the
	// harness writes, the game deletes, nothing runs, and it looks as if the
	// bridge had stopped listening.
	char pending[FILEMGR_PATH_SIZE];
	snprintf(pending, sizeof(pending), "%sopencode-cmd.read", CFileMgr::GetRootDirName());

	remove(pending);
	if(rename(path, pending) != 0)
		return;	// nothing to do, or the writer still has it open

	FILE *f = fopen(pending, "r");
	if(f != nil){
		// a lua line the harness sends can be long; 256 split it in two and the
	// halves ran as separate commands
	char line[1024];
		while(fgets(line, sizeof(line), f))
			RunCommand(line);
		fclose(f);
	}
	remove(pending);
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
