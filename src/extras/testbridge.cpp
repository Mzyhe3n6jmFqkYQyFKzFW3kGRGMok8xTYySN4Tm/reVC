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
#include "CarAI.h"
#include "PathFind.h"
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
#include "Camera.h"
#include "Coronas.h"
#ifdef EXTENDED_PIPELINES
#include "CoralAO.h"
#include "CoralHDR.h"
#include "CoralLights.h"
#include "CoralMaterials.h"
#include "coral.h"
#endif
#include "CoralShadow.h"
#include "Draw.h"
#include "Radar.h"
#include "Gps.h"
#include "AnimBlendAssociation.h"
#include "interp.h"
#include "LodGen.h"
#include "LodGenRustShim.h"
#include "Clouds.h"
#include "rpmatfx.h"

#include "../skel/platform.h"
#include "testbridge.h"
#include "debugmenu.h"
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
// The grab guard's own counters: a burst of retries and a named failure are the
// only outcomes that make a missing frame visible in the record.
static int32 s_shotRetries;
static int32 s_grabsRetried;
static int32 s_grabsFailed;
static int32 s_extentFailed; // shots whose client and swap chain disagreed
// What the frame that was grabbed held: meshes with an albedo view and
// without one. A flat frame that kept a magenta quad lost the textured path.
static uint64 s_grabTextured, s_grabUntextured;
static uint32 s_grabAlbedoNil;
// Why a shot was retried, counted apart: a guard that retries a third of
// the frames is either catching a common defect or rejecting good frames,
// and the headline count cannot tell those apart.
static int32 s_retriesFlat, s_retriesEdge, s_retriesExtent;
static int32 s_grabClientW, s_grabClientH, s_grabSwapW, s_grabSwapH;
// A burst of consecutive frames: "shot burst N" writes N frames from inside the
// frame loop, one per rendered frame. A shot a second cannot see an alternation
// of two frames in flight - the sample lands on the same slot every time - and a
// screen recording cannot be counted. This is the only honest instrument for
// "every other frame is wrong".
static int32 s_burstRemaining;
static int32 s_burstIndex;
static bool s_vehicleTrace;

// The optional test field of coronas (`coronas field <n>`): how many, where the
// field starts, and the two axes it grows along. Fixed in the world when the
// command runs, so two frames of one run show the same sprites.
static int s_testCoronas;
static CVector s_testCoronaOrigin;
static CVector s_testCoronaFwd;
static CVector s_testCoronaRight;

// The camera the bridge drives. The game recomputes its own camera every frame,
// so these are settings, not a pose: the free camera is fed them every frame
// (AimFreeCamera) and CCamera::Process builds the frame from them, or, with
// `cam raw on`, TestBridgeCameraOverride writes them into the matrix after
// CGame::Process and before anything is culled or drawn.
// yaw is degrees clockwise from +Y (north), pitch is degrees up, which is what
// turns "look there" into something a person can aim with `cam rotate`.
static bool s_camOn;
static CVector s_camPos;
static float s_camYaw;
static float s_camPitch;
static bool s_camFovOn;
static float s_camFov;

// How the pose above reaches the frame. Off is the free camera: the game's own
// world-viewer camera (Ctrl+B) is aimed from here and CCamera::Process renders
// from it, so streaming, culling and the LOD distance follow the view the way
// they follow a player's. On is `cam raw`, the matrix written after the game
// has processed its camera: the right tool when the thing under test is the
// cull itself, and the old behaviour of `cam pos`.
static bool s_camRaw;
// The world viewer is taken over for as long as the free camera is aimed; the
// two flags say whether it was already on, so `cam raw on` and `cam off` can
// put the game back the way they found it.
static bool s_freeCamWasOn;
static bool s_freeCamTook;

// Free cam orbit: instead of overwriting the camera matrix, the free cam's
// Process_FollowPed_Rotation is fed a Source around the ped, and its own
// process keeps deriving the angles from it. Held like the override so the
// game's smoothing does not pull the camera back behind the player between
// commands.
static bool s_orbitOn;
static float s_orbitYaw, s_orbitPitch, s_orbitDist;
// Free cam only takes over the follow camera when the mouse camera is off: with
// it on, Process_FollowPedWithMouse owns the angles and ignores Source. The
// value is remembered so `cam freecam off` puts the player's setting back; the
// build starts with the mouse camera on.
static bool s_mouseCamWasOn = true;
static bool
    s_mouseCamStolen; // the bridge turned the mouse camera off, so restore it
// Set by `cam player`: the orbit's angles are the direction the camera looks
// instead of where it stands around the player (see ApplyCameraOrbit).
static bool s_orbitView;

// The view as the player would really see it. `cam pos` moves the camera matrix
// only, and streaming, culling, the LOD tiles and the traffic all follow the
// player, so a view of a district from far away is a picture a player never
// gets. `cam player` moves the player and lets the game's own camera look, then
// waits for the streamed models of the new view to arrive.
static bool s_playerView;
static bool s_playerViewWait;
static uint32 s_playerViewStart;
static int s_playerViewFrames;
static int s_playerViewPeak; // the most models the new view asked for at once
static uint32 s_playerViewBusy; // when the stream was last still reading

// `player hover`: a ped cannot stand in the air, so this holds his z and zeroes
// the vertical speed the engine re-applies every tick, the way s_vehSpeedHold
// holds a car's speed.
static bool s_hoverOn;
static float s_hoverZ;

// The vehicle the veh commands act on when the player is not in one, and the
// input they hold. The pad is the only way to accelerate and steer the player's
// own car: the game reads it every tick and would overwrite any speed written
// into the vehicle instead.
static CVehicle *s_veh;
static bool s_vehDrive;
static float s_vehThrottle, s_vehSteer, s_vehBrake;
static bool s_vehSpeedHold;
static float s_vehSpeed;
static float s_vehSpeedHeading;
static bool s_vehHandbrake;
static bool s_vehInvuln;

// Handing the car to the engine's own driving AI: the AI does the driving, the
// bridge only keeps the target, the cruise speed and the finish condition.
static bool s_autoActive;
static bool s_autoDone; // asked to finish: stop the car and report the outcome
static int
    s_autoResult; // AUTO_*, why the run ended (or that it is still going)
static CVector s_autoTarget;
static float s_autoSpeed;
static float s_autoBest;
static uint32 s_autoStart;
static uint32 s_autoBestTime;
static int s_autoDriver; // handle of the driver the bridge spawned, -1 for none

// Why an autopilot run ended. "arrived" must mean inside the arrival radius and
// nothing else: a car that gave up 95 m away is a stall, and a test that treats
// it as an arrival is a test that lies.
enum {
  AUTO_DRIVING,
  AUTO_ARRIVED,
  AUTO_STOPPED_SHORT,
  AUTO_STALLED,
  AUTO_DESTROYED,
  AUTO_CANCELLED
};

static const char *AutoResultName(int result) {
  switch (result) {
  case AUTO_DRIVING:
    return "driving";
  case AUTO_ARRIVED:
    return "arrived";
  case AUTO_STOPPED_SHORT:
    return "stoppedShort";
  case AUTO_STALLED:
    return "stalled";
  case AUTO_DESTROYED:
    return "destroyed";
  case AUTO_CANCELLED:
    return "cancelled";
  }
  return "driving";
}

// Walking: the pad moves a ped relative to the camera, so the heading here is
// turned into a stick direction against TheCamera.Orientation every frame.
static bool s_pedWalk;
static float s_pedWalkHeading;

// Speed measured from where the car actually went, because a car driven by its
// wheels does not keep its ground speed in m_vecMoveSpeed: the engine's
// velocity is what a body is pushed with, not what a rolling car travels.
// Sampled over a short window so a value written between two physics ticks does
// not read zero.
static int s_vehGroundHandle = -1;
static uint32 s_vehGroundStart;
static float s_vehGroundDist;
static float s_vehGroundSpeed;
static CVector s_vehGroundLast;

static CVehicle *TargetVehicle(void);
static float VehicleHeading(CVehicle *veh);
static void UpdateGroundSpeed(void);
static int CollectPlayerVehicles(int *handles, int max);
static void ReportOrbit(float *yaw, float *pitch, float *dist);
static float OrbitMaxDist(void);
static void PlayerViewCommand(const char *arg);
static void PlayerHover(bool on);

// The engine moves a physical by m_vecMoveSpeed * CTimer::GetTimeStep(), and a
// time step is counted in 1/50 s (CTimer::GetTimeStepInSeconds divides by 50),
// so a body's stored velocity is metres per second divided by this.
static const float SPEED_UNITS = 50.0f;

// The settings file is read by re3.cpp; this is the same parser the rest of the
// engine asks for its settings.
bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);

// The window title is how a person tells several installs apart: the two of them
// can be running the same build, driving the same camera, and the only thing
// that differs on screen before the world draws is the title bar.
#if defined _WIN32
#include <windows.h>

// The game's own window, found by process id rather than by the skel's global,
// which is only declared when DirectInput headers happen to be in scope.
static BOOL CALLBACK TitleWindow(HWND w, LPARAM param) {
  DWORD pid = 0;
  GetWindowThreadProcessId(w, &pid);
  if (pid != GetCurrentProcessId() || !IsWindowVisible(w))
    return TRUE;
  if (GetWindow(w, GW_OWNER) != nil)
    return TRUE;
  *(HWND *)param = w;
  return FALSE;
}
#endif

static void SetWindowTitle(const char *text) {
#if defined _WIN32
  HWND window = nil;
  EnumWindows(TitleWindow, (LPARAM)&window);
  if (window != nil && text != nil && text[0] != '\0')
    SetWindowTextA(window, text);
#else
  (void)text;
#endif
}

// The install folder is the part that differs, and the game's own title does not
// mention it. "reVC - agent-d12" is enough to know which window to watch.
static void SetWindowTitleFromInstall(void) {
  const char *root = CFileMgr::GetRootDirName();
  if (root == nil)
    return;
  char folder[64];
  size_t len = strlen(root);
  while (len > 0 && (root[len - 1] == '\\' || root[len - 1] == '/'))
    len--;
  size_t start = len;
  while (start > 0 && root[start - 1] != '\\' && root[start - 1] != '/')
    start--;
  size_t n = len - start;
  if (n == 0 || n >= sizeof(folder))
    return;
  memcpy(folder, root + start, n);
  folder[n] = '\0';
  char title[96];
  snprintf(title, sizeof(title), "reVC - %s", folder);
  SetWindowTitle(title);
}

static void Init(void) {
  if (s_initDone)
    return;
  s_initDone = true;
  uint32 on = 0;
  if (ReadSettingFromFile("revc.toml", "Debug", "TestBridge", &on))
    s_enabled = on != 0;
  if (s_enabled) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: watching for %sopencode-cmd.txt\n",
         CFileMgr::GetRootDirName());
    // Several installs can be running at once, and the window title is the only
    // thing that tells a person which one is which. The install's own folder
    // name is the part that differs; the game's title does not mention it.
    SetWindowTitleFromInstall();
  }
}

// The key is read straight from the file by this module, so the save has to
// write it back: otherwise it is dropped on exit and the next run comes up with
// the bridge off and no way to drive it.
extern void StoreIni(const char *cat, const char *key, int32 val);

void TestBridgeSaveSettings(void) {
  // The key is only this module's after Init has read it. A settings save
  // that runs earlier (the frontend normalises the file at startup) would
  // otherwise write the not-yet-read default of 0 and turn the bridge off for
  // the very run that was about to use it.
  if (!s_initDone)
    return;
  StoreIni("Debug", "TestBridge", s_enabled ? 1 : 0);
}

// The bridge's own files sit next to the game, and the root dir keeps the
// backslashes the rest of the game's paths use; the C library wants this
// system's own separator.
static void BridgePath(char *out, size_t size, const char *name) {
  char joined[FILEMGR_PATH_SIZE];
  snprintf(joined, sizeof(joined), "%s%s", CFileMgr::GetRootDirName(), name);
  CPHostPath(joined, out, size);
}

static float BridgeHeadingFromForward(const CVector &f);

static void WriteState(void) {
  char path[FILEMGR_PATH_SIZE];
  BridgePath(path, sizeof(path), "opencode-state.json");

  FILE *f = fopen(path, "w");
  if (f == nil)
    return;

  const size_t MB = 1024 * 1024;
  CPed *ped = FindPlayerPed();
  CPlayerInfo &player = CWorld::Players[CWorld::PlayerInFocus];

  fprintf(f, "{\n");
  fprintf(f, "  \"fps\": %.1f,\n", FramesPerSecond);
  fprintf(f, "  \"frameMs\": %.1f,\n", CTimer::GetFrameDelta() * 1000.0f);
  fprintf(f, "  \"clock\": {\"hour\": %d, \"minute\": %d},\n",
          (int)CClock::GetHours(), (int)CClock::GetMinutes());
  // The camera the frame was taken from, when the bridge aimed one. A
  // comparison frame is only comparable with another taken from the same pose,
  // and a pose the game's own camera is free to pull back a couple of degrees
  // is not the same pose. A gate holds it and re-sends it before the shutter;
  // this line is what lets someone else see what was held.
  if (s_camOn)
    fprintf(f,
            "  \"camera\": {\"x\": %.3f, \"y\": %.3f, \"z\": %.3f, "
            "\"yaw\": %.3f, \"pitch\": %.3f, \"fov\": %.1f, \"free\": %s, "
            "\"raw\": %s},\n",
            s_camPos.x, s_camPos.y, s_camPos.z, s_camYaw, s_camPitch,
            s_camFovOn ? s_camFov : 0.0f, TheCamera.bFreeCam ? "true" : "false",
            s_camRaw ? "true" : "false");
  else
    fprintf(f, "  \"camera\": {\"held\": false},\n");
  // The size the frame is drawn into against the size it is presented in. A
  // client narrower than the swap chain leaves an undrawn strip - the user's
  // original "flicker" - and it is asserted per shot. The harness reads this to
  // *verify* a resize before it takes a frame.
  {
    int32 cw = RsGlobal.maximumWidth, ch = RsGlobal.maximumHeight;
    int32 rw2 = 0, rh2 = 0;
    if (Scene.camera != nil && RwCameraGetRaster(Scene.camera) != nil) {
      rw2 = RwRasterGetWidth(RwCameraGetRaster(Scene.camera));
      rh2 = RwRasterGetHeight(RwCameraGetRaster(Scene.camera));
    }
    uint32 sw = 0, sh = 0;
#if defined RW_VULKAN
    rw::vulkan::windowExtent(&sw, &sh);
#endif
    fprintf(f,
            "  \"extent\": {\"cw\": %d, \"ch\": %d, \"rw\": %d, \"rh\": %d, "
            "\"sw\": %u, \"sh\": %u, \"agree\": %s},\n", cw, ch, rw2, rh2, sw, sh,
            (sw != 0 && cw == (int32)sw && ch == (int32)sh && rw2 == (int32)sw &&
             rh2 == (int32)sh) ? "true" : "false");
  }
  // The camera the frame was actually *drawn* from. `camera` above is the pose
  // that was asked for; the free camera glides, the matrix override follows an
  // aim call a frame late, and a pose can sit inside geometry - all three have
  // produced wrong measurements tonight, and this is the line that makes a frame
  // checkable after the fact.
  {
    float rx = 0.0f, ry = 0.0f, rz = 0.0f, ax = 0.0f, ay = 0.0f, az = 0.0f;
    if (Scene.camera != nil && RwCameraGetFrame(Scene.camera) != nil) {
      const RwMatrix *ltm = RwFrameGetLTM(RwCameraGetFrame(Scene.camera));
      rx = ltm->pos.x;
      ry = ltm->pos.y;
      rz = ltm->pos.z;
      ax = ltm->at.x;
      ay = ltm->at.y;
      az = ltm->at.z;
    }
    fprintf(f,
            "  \"render\": {\"x\": %.3f, \"y\": %.3f, \"z\": %.3f, "
            "\"atx\": %.4f, \"aty\": %.4f, \"atz\": %.4f},\n", rx, ry, rz, ax, ay, az);
  }
  // The sky is part of the picture, and it is not a function of the clock
  // alone: the timecycle row decides the colours and the cloud layer drifts
  // with how long the game has been running. Both are logged, because a pair
  // of frames taken minutes apart otherwise differs in the sky and the
  // difference is read as a renderer bug.
  fprintf(f,
          "  \"weather\": {\"row\": %d, \"old\": %d, \"new\": %d, "
          "\"forced\": %d, \"interp\": %.3f, \"clouds\": %.3f, "
          "\"glare\": %.3f, \"extraSun\": %.3f, "
          "\"cloudRotation\": %.6f, \"individualRotation\": %u},\n",
          (int)CWeather::WeatherTypeInList, (int)CWeather::OldWeatherType,
          (int)CWeather::NewWeatherType, (int)CWeather::ForcedWeatherType,
          CWeather::InterpolationValue, CWeather::CloudCoverage,
          CWeather::SunGlare, CWeather::ExtraSunnyness,
          CClouds::CloudRotation, (unsigned)CClouds::IndividualRotation);
  fprintf(f, "  \"paused\": %s,\n", CTimer::GetIsPaused() ? "true" : "false");
  fprintf(f, "  \"menu\": %s,\n",
          FrontEndMenuManager.m_bMenuActive ? "true" : "false");
  // The frontend fades and draws itself; the counters say whether it is
  // actually visible, which is what a black screen is usually about.
  fprintf(f,
          "  \"frontend\": {\"screen\": %d, \"option\": %d, \"firstStart\": "
          "%d, \"fadeAlpha\": %d, \"sprites\": %s, \"changing\": %s, "
          "\"allowNavigation\": %s, \"gameNotLoaded\": %s},\n",
          FrontEndMenuManager.m_nCurrScreen, FrontEndMenuManager.m_nCurrOption,
          FrontEndMenuManager.m_firstStartCounter,
          FrontEndMenuManager.m_nMenuFadeAlpha,
          FrontEndMenuManager.m_bSpritesLoaded ? "true" : "false",
          FrontEndMenuManager.bMenuChangeOngoing ? "true" : "false",
          FrontEndMenuManager.m_AllowNavigation ? "true" : "false",
          FrontEndMenuManager.m_bGameNotLoaded ? "true" : "false");
  fprintf(f, "  \"gameLoaded\": %s,\n",
          CPools::GetPtrNodePool() != nil ? "true" : "false");
  // The interior the game thinks it is in, and the scripts still running:
  // "the door did nothing" is usually an area the game never left.
  fprintf(f, "  \"area\": %d,\n", CGame::currArea);
  {
    fprintf(f, "  \"scripts\": [");
    for (int i = 0; i < CScriptThreads::Count(); i++)
      fprintf(f, "%s\"%s\"", i ? ", " : "", CScriptThreads::NameAt(i));
    fprintf(f, "],\n");
  }
  fprintf(
      f,
      "  \"pools\": {\"buildings\": %d, \"dummies\": %d, \"objects\": %d, "
      "\"peds\": %d, \"vehicles\": %d},\n",
      CPools::GetPtrNodePool() ? CPools::GetBuildingPool()->GetNoOfUsedSpaces()
                               : 0,
      CPools::GetPtrNodePool() ? CPools::GetDummyPool()->GetNoOfUsedSpaces()
                               : 0,
      CPools::GetPtrNodePool() ? CPools::GetObjectPool()->GetNoOfUsedSpaces()
                               : 0,
      CPools::GetPtrNodePool() ? CPools::GetPedPool()->GetNoOfUsedSpaces() : 0,
      CPools::GetPtrNodePool() ? CPools::GetVehiclePool()->GetNoOfUsedSpaces()
                               : 0);
  fprintf(f,
          "  \"memory\": {\"budgetMB\": %u, \"totalMB\": %u, \"poolsMB\": %u, "
          "\"heapMB\": %u, \"videoMB\": %u, \"audioMB\": %u, \"streamMB\": %u, "
          "\"radarMB\": %.1f, \"radarTiles\": %d, \"radarTotalTiles\": %d, "
          "\"radarPng\": %d, \"radarRegions\": %d},\n",
          (uint32)(PoolBudgetUsed() / MB), (uint32)(PoolBudgetTotal() / MB),
          (uint32)((PoolBudgetUsed() - PoolBudgetRwUsed() -
                    PoolBudgetVideoUsed() - PoolBudgetAudioUsed()) /
                   MB),
          (uint32)(PoolBudgetRwUsed() / MB),
          (uint32)(PoolBudgetVideoUsed() / MB),
          (uint32)(PoolBudgetAudioUsed() / MB),
          (uint32)(CStreaming::ms_memoryUsed / MB),
          CRadar::GetTextureMemory() / (double)MB, CRadar::GetLoadedTileCount(),
          CRadar::GetLoadedTileTotal(), CRadar::GetLoadedPngCount(),
          CRadar::GetRegionCount());
  // The population, because "no pedestrians anywhere" is either the density a
  // script set or the population deciding not to create any. Before a level is
  // loaded the zone table is not there, so only report the multipliers.
  if (CPools::GetPtrNodePool() == nil) {
    fprintf(f,
            "  \"population\": {\"pedDensity\": %.2f, \"carDensity\": %.2f, "
            "\"maxPeds\": %d, \"totalPeds\": %d, \"totalMissionPeds\": %d},\n",
            CPopulation::PedDensityMultiplier, CCarCtrl::CarDensityMultiplier,
            CPopulation::MaxNumberOfPedsInUse, (int)CPopulation::ms_nTotalPeds,
            (int)CPopulation::ms_nTotalMissionPeds);
  } else {
    CZoneInfo zoneInfo;
    CVector pos = ped ? ped->GetPosition() : CVector(0.0f, 0.0f, 0.0f);
    CTheZones::GetZoneInfoForTimeOfDay(&pos, &zoneInfo);
    CZone *zone = CTheZones::FindInformationZoneForPosition(&pos);
    fprintf(f,
            "  \"population\": {\"pedDensity\": %.2f, \"carDensity\": %.2f, "
            "\"maxPeds\": %d, \"totalPeds\": %d, \"totalMissionPeds\": %d, "
            "\"pedNumber\": %.2f, \"roadDensity\": %.2f, \"zonePed\": %d, "
            "\"zoneCar\": %d, \"interior\": %s, "
            "\"zoneName\": \"%s\", \"zoneDay\": %d, \"zoneNight\": %d},\n",
            CPopulation::PedDensityMultiplier, CCarCtrl::CarDensityMultiplier,
            CPopulation::MaxNumberOfPedsInUse, (int)CPopulation::ms_nTotalPeds,
            (int)CPopulation::ms_nTotalMissionPeds,
            CIniFile::PedNumberMultiplier, player.m_fRoadDensity,
            (int)zoneInfo.pedDensity, (int)zoneInfo.carDensity,
            CGame::IsInInterior() ? "true" : "false", zone ? zone->name : "-",
            zone ? zone->zoneinfoDay : -1, zone ? zone->zoneinfoNight : -1);
  }

  if (ped) {
    CVector pos = ped->GetPosition();
    int handles[4];
    int drivers = CollectPlayerVehicles(handles, 4);
    fprintf(f,
            "  \"player\": {\"x\": %.1f, \"y\": %.1f, \"z\": %.1f, \"health\": "
            "%.0f, \"armour\": %.0f, "
            "\"hover\": %s, \"hoverZ\": %.2f, "
            "\"inVehicle\": %s, \"inVehicleHandle\": %d, \"inVehicleModel\": "
            "\"%s\", \"drivenVehicles\": [",
            pos.x, pos.y, pos.z, ped->m_fHealth, ped->m_fArmour,
            s_hoverOn ? "true" : "false", s_hoverZ,
            ped->bInVehicle ? "true" : "false",
            ped->bInVehicle && ped->m_pMyVehicle
                ? CPools::GetVehiclePool()->GetIndex(ped->m_pMyVehicle)
                : -1,
            ped->bInVehicle && ped->m_pMyVehicle &&
                    CModelInfo::GetModelInfo(ped->m_pMyVehicle->GetModelIndex())
                ? CModelInfo::GetModelInfo(ped->m_pMyVehicle->GetModelIndex())
                      ->GetModelName()
                : "-");
    for (int i = 0; i < drivers && i < 4; i++)
      fprintf(f, "%s%d", i ? ", " : "", handles[i]);
    fprintf(f, "]},\n");
    // two cars with the player as their driver is the bug that leaves the
    // old one answering the pad; say it out loud rather than quietly
    if (drivers > 1) {
      fprintf(f,
              "  \"playerVehicleWarning\": \"%d vehicles have the player as "
              "driver\",\n",
              drivers);
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: WARNING %d vehicles have the player as driver",
           drivers);
    }
  } else
    fprintf(f, "  \"player\": null,\n");
  (void)player;

  // What the pad and the vehicle say, so a run can tell "the key did not
  // reach the game" from "the car did not move".
  {
    CPad *pad = CPad::GetPad(0);
    CVehicle *veh = ped && ped->bInVehicle ? ped->m_pMyVehicle : nil;
    CVector speed = veh ? veh->GetSpeed() : CVector(0.0f, 0.0f, 0.0f);
    fprintf(f,
            "  \"input\": {\"controlsDisabled\": %s, \"accelerate\": %d, "
            "\"steer\": %d, \"speed\": %.1f, \"mode\": %d, \"cross\": %d, "
            "\"tempCross\": %d, \"station\": %d},\n",
            pad->ArePlayerControlsDisabled() ? "true" : "false",
            pad->GetAccelerate(), pad->GetSteeringLeftRight(),
            speed.Magnitude(), pad->GetMode(), pad->NewState.Cross,
            pad->PCTempKeyState.Cross, veh ? (int)veh->m_nRadioStation : -1);
  }

  // The far field: what the bake produced and what the last frame drew, because
  // a coverage claim is worth nothing without the numbers behind it.
  {
    LodMemoryStats crate;
    LodGenRust::MemoryStats(crate);
    fprintf(f,
            "  \"lod\": {\"mode\": \"%s\", \"enabled\": %s, "
            "\"chunks\": %d, \"components\": %d, \"builtTiles\": %d, "
            "\"perLevel\": [%d, %d, %d, %d], "
            "\"triangles\": %d, \"geometryMB\": %.1f, \"atlasMB\": %.1f, "
            "\"atlasPages\": %d, \"bakeSeconds\": %.2f, "
            "\"ring\": [%.0f, %.0f, %.0f], \"unit\": %.0f, "
            "\"draws\": %d, \"drawsPerLevel\": [%d, %d, %d, %d], "
            "\"renderMs\": %.2f, \"missingModels\": %d, "
            "\"missingInView\": 0, \"coarserInView\": 0, "
            "\"atlasSize\": %d, \"threads\": %d, "
            "\"crateProxyMB\": %.1f, \"crateTexMB\": %.1f},\n",
            LodGen::Generated() ? "generated" : "original",
            LodGen::Wanted() ? "true" : "false", LodGen::ChunkCount,
            LodGen::ComponentCount, LodGen::ChunkLevelsBuilt,
            LodGen::BuiltPerLevel[0], LodGen::BuiltPerLevel[1],
            LodGen::BuiltPerLevel[2], LodGen::BuiltPerLevel[3],
            LodGen::ChunkTris, (double)LodGen::ChunkBytes / (1024.0 * 1024.0),
            (double)LodGen::AtlasBytes / (1024.0 * 1024.0), LodGen::AtlasPages,
            (double)LodGen::BakeSeconds, (double)LodGen::Distance,
            (double)LodGen::FarDistance, (double)LodGen::CoarseDistance,
            (double)LodGen::ChunkUnit, LodGen::LastFrameChunks,
            LodGen::LastFrameDraws[0], LodGen::LastFrameDraws[1],
            LodGen::LastFrameDraws[2], LodGen::LastFrameDraws[3],
            (double)LodGen::LastFrameMs, LodGen::ChunkDroppedTris,
            (int)LodGen::AtlasSize, (int)LodGen::Threads,
            (double)crate.proxy_mesh_bytes / (1024.0 * 1024.0),
            (double)crate.texture_pixel_bytes / (1024.0 * 1024.0));
  }

  // Every vehicle, so a car that sits still says why: no driver, still held
  // for collision, or the status it was left in.
  fprintf(f, "  \"vehicles\": [");
  {
    CVehiclePool *pool = CPools::GetVehiclePool();
    int written = 0;
    for (int i = 0; pool != nil && i < pool->GetSize(); i++) {
      CVehicle *v = pool->GetSlot(i);
      if (v == nil)
        continue;
      CVector pos = v->GetPosition();
      CBaseModelInfo *mi = CModelInfo::GetModelInfo(v->GetModelIndex());
      fprintf(
          f,
          "%s{\"handle\": %d, \"model\": \"%s\", \"x\": %.1f, \"y\": %.1f, "
          "\"z\": %.1f, "
          "\"speed\": %.1f, \"driver\": %d, \"pedState\": %d, \"static\": %s, "
          "\"isStatic\": %s, "
          "\"status\": %d, \"waypoint\": %d, \"cruise\": %d}",
          written ? ", " : "", pool->GetIndex(v), mi ? mi->GetModelName() : "?",
          pos.x, pos.y, pos.z, v->GetSpeed().Magnitude(),
          v->pDriver ? CPools::GetPedPool()->GetIndex(v->pDriver) : -1,
          v->pDriver ? (int)v->pDriver->GetPedState() : -1,
          v->bIsStaticWaitingForCollision ? "true" : "false",
          v->bIsStatic ? "true" : "false", (int)v->GetStatus(),
          (int)v->AutoPilot.m_nCarMission, (int)v->AutoPilot.m_nCruiseSpeed);
      written++;
    }
  }
  fprintf(f, "],\n");

  // Where the camera really is, and what a veh command would act on: a test
  // that says "put the camera there" wants to read back where it went. The
  // camera block also says which path produced the frame - the game's own free
  // camera, or the matrix written after it - so a run can be audited instead of
  // assumed.
  {
    CMatrix &m = TheCamera.GetMatrix();
    CVector fwd = m.GetForward();
    fwd.Normalise();
    CVector pos = m.GetPosition();
    float orbitYaw, orbitPitch, orbitDist;
    ReportOrbit(&orbitYaw, &orbitPitch, &orbitDist);
    fprintf(f,
            "  \"camera\": {\"override\": %s, \"fovOverride\": %s, "
            "\"freeCam\": %s, "
            "\"free\": %s, \"raw\": %s, \"worldViewer\": %s, "
            "\"orbit\": %s, \"orbitYaw\": %.1f, \"orbitPitch\": %.1f, "
            "\"orbitDist\": %.2f, "
            "\"playerView\": %s, "
            "\"x\": %.2f, \"y\": %.2f, \"z\": %.2f, "
            "\"mode\": %d, \"mouseCam\": %s, "
            "\"fx\": %.3f, \"fy\": %.3f, \"fz\": %.3f, \"fov\": %.1f, \"yaw\": "
            "%.1f, \"pitch\": %.1f},\n",
            s_camOn ? "true" : "false", s_camFovOn ? "true" : "false",
            TheCamera.bFreeCam ? "true" : "false",
            TheCamera.bFreeCamAim ? "true" : "false", s_camRaw ? "true" : "false",
            TheCamera.WorldViewerBeingUsed ? "true" : "false",
            s_orbitOn ? "true" : "false",
            orbitYaw, orbitPitch, orbitDist, s_playerView ? "true" : "false",
            pos.x, pos.y, pos.z, (int)TheCamera.Cams[TheCamera.ActiveCam].Mode,
            CCamera::m_bUseMouse3rdPerson ? "true" : "false", fwd.x, fwd.y,
            fwd.z, CDraw::GetFOV(), RADTODEG(Atan2(fwd.x, fwd.y)),
            RADTODEG(Asin(Clamp(fwd.z, -1.0f, 1.0f))));
  }
  // The render interpolation, as it ran on the last frame: the counts say that
  // the blending is on, and 0/0 means it is not (or that nothing qualified).
  {
    int entities, slots, slotsMax, bones;
    InterpDebugCounts(&entities, &slots, &slotsMax, &bones);
    fprintf(
        f,
        "  \"interp\": {\"bones\": %s, \"cull\": %.1f, "
        "\"blendedEntities\": %d, \"boneSlots\": %d, \"boneSlotCapacity\": %d, "
        "\"blendedBones\": %d},\n",
        Interp::Bones ? "true" : "false", Interp::Cull, entities, slots,
        slotsMax, bones);
  }

  // The player, so a sequence test can aim at him and say whether he stayed
  // where it put him: an image cannot tell "the animation froze" from "he
  // walked out of the crop".
  {
    CPed *pp = FindPlayerPed();
    if (pp == nil) {
      fprintf(f, "  \"player\": null,\n");
    } else {
      CVector pos = pp->GetPosition();
      fprintf(f,
              "  \"player\": {\"x\": %.2f, \"y\": %.2f, \"z\": %.2f, "
              "\"inVehicle\": %s, \"pedState\": %d, \"moveState\": %d, "
              "\"heading\": %.1f, \"health\": %.0f},\n",
              pos.x, pos.y, pos.z, pp->bInVehicle ? "true" : "false",
              (int)pp->GetPedState(), (int)pp->m_nMoveState,
              BridgeHeadingFromForward(pp->GetForward()), pp->m_fHealth);
    }
  }

  {
    CVehicle *v = TargetVehicle();
    if (v == nil) {
      fprintf(f, "  \"testVehicle\": null,\n");
    } else {
      CVector pos = v->GetPosition();
      CBaseModelInfo *mi = CModelInfo::GetModelInfo(v->GetModelIndex());
      fprintf(
          f,
          "  \"testVehicle\": {\"handle\": %d, \"model\": \"%s\", \"x\": %.2f, "
          "\"y\": %.2f, \"z\": %.2f, "
          "\"heading\": %.1f, \"speed\": %.2f, \"forwardSpeed\": %.2f, "
          "\"groundSpeed\": %.2f, \"health\": %.0f, "
          "\"inWater\": %s, \"upZ\": %.3f, \"status\": %d, \"invuln\": %s},\n",
          CPools::GetVehiclePool()->GetIndex(v), mi ? mi->GetModelName() : "?",
          pos.x, pos.y, pos.z, VehicleHeading(v),
          v->GetSpeed().Magnitude() / SPEED_UNITS,
          DotProduct(v->GetSpeed(), v->GetForward()) / SPEED_UNITS,
          s_vehGroundSpeed, v->m_fHealth, v->bIsInWater ? "true" : "false",
          v->GetUp().z, (int)v->GetStatus(), s_vehInvuln ? "true" : "false");
      fprintf(f,
              "  \"autopilot\": {\"active\": %s, \"arrived\": %s, \"result\": "
              "\"%s\", "
              "\"targetX\": %.1f, \"targetY\": %.1f, "
              "\"distance\": %.1f, \"mission\": %d, \"cruiseSpeed\": %d, "
              "\"driver\": %d},\n",
              s_autoActive ? "true" : "false",
              s_autoResult == AUTO_ARRIVED ? "true" : "false",
              AutoResultName(s_autoResult), s_autoTarget.x, s_autoTarget.y,
              (v->GetPosition() - s_autoTarget).Magnitude2D(),
              (int)v->AutoPilot.m_nCarMission, (int)v->AutoPilot.m_nCruiseSpeed,
              s_autoDriver);
    }
  }

  fprintf(f, "  \"mods\": [");
  for (int i = 0; i < CModLoader::GetModCount(); i++)
    fprintf(f, "%s{\"name\": \"%s\", \"on\": %s}", i ? ", " : "",
            CModLoader::GetModName(i),
            CModLoader::GetModEnabled(i) ? "true" : "false");
  fprintf(f, "]\n}\n");

  fclose(f);
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: state written\n");
}

static int FindMod(const char *name) {
  for (int i = 0; i < CModLoader::GetModCount(); i++)
    if (strcmp(CModLoader::GetModName(i), name) == 0)
      return i;
  return -1;
}

// A model by name or by id.
static int FindModel(const char *name) {
  int id = atoi(name);
  if (id > 0 && id < MODELINFOSIZE && CModelInfo::GetModelInfo(id))
    return id;

  int index = -1;
  if (CModelInfo::GetModelInfo(name, &index))
    return index;
  return -1;
}

static void UpdateGroundSpeed(void) {
  CVehicle *veh = TargetVehicle();
  int handle = veh ? CPools::GetVehiclePool()->GetIndex(veh) : -1;
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (veh == nil || handle != s_vehGroundHandle) {
    s_vehGroundHandle = handle;
    s_vehGroundStart = now;
    s_vehGroundDist = 0.0f;
    s_vehGroundSpeed = 0.0f;
    if (veh != nil)
      s_vehGroundLast = veh->GetPosition();
    return;
  }
  CVector pos = veh->GetPosition();
  s_vehGroundDist += (pos - s_vehGroundLast).Magnitude();
  s_vehGroundLast = pos;
  if (now - s_vehGroundStart >= 250) {
    s_vehGroundSpeed = s_vehGroundDist * 1000.0f / (now - s_vehGroundStart);
    s_vehGroundStart = now;
    s_vehGroundDist = 0.0f;
  }
}

// The vehicle the veh commands act on: the one the player is sitting in, else
// the last one this bridge spawned.
static CVehicle *TargetVehicle(void) {
  CPed *ped = FindPlayerPed();
  if (ped != nil && ped->bInVehicle && ped->m_pMyVehicle != nil)
    return ped->m_pMyVehicle;
  if (s_veh != nil && IsVehiclePointerValid(s_veh))
    return s_veh;
  return nil;
}

// ---------------------------------------------------------------- camera

// yaw 0 = +Y (north), clockwise, pitch up: the one convention every "heading"
// in this bridge means, so a heading, a camera angle and a walk direction are
// the same number.
static CVector AnglesToForward(float yawDeg, float pitchDeg) {
  float yaw = DEGTORAD(yawDeg);
  float pitch = DEGTORAD(pitchDeg);
  float cp = Cos(pitch);
  return CVector(Sin(yaw) * cp, Cos(yaw) * cp, Sin(pitch));
}

// Start from where the game left the camera, so the first `cam rotate` turns
// the view that is already on screen instead of jumping to yaw 0.
static void CameraSeed(void) {
  if (s_camOn)
    return;
  s_camOn = true;
  CMatrix &m = TheCamera.GetMatrix();
  s_camPos = m.GetPosition();
  CVector f = m.GetForward();
  f.Normalise();
  s_camPitch = RADTODEG(Asin(Clamp(f.z, -1.0f, 1.0f)));
  s_camYaw = RADTODEG(Atan2(f.x, f.y));
}

// The free cam's rotation camera is the only camera the bridge can drive frame
// to frame, so anything that wants the game's own camera has to take it over:
// with the mouse camera on, Process_FollowPedWithMouse keeps the angles to
// itself and ignores Source (Cam.cpp:190).
static void TakeFreeCam(void) {
  if (!TheCamera.bFreeCam)
    s_mouseCamWasOn = CCamera::m_bUseMouse3rdPerson;
  CCamera::m_bUseMouse3rdPerson = false;
  s_mouseCamStolen = true;
  TheCamera.bFreeCam = true;
}

// The pose goes to the game's free camera, the one Ctrl+B enters. It is a
// camera of CCamera, processed and rendered like the player's own, so nothing
// here writes the matrix: the camera is aimed and the game does the rest.
static void AimFreeCamera(void) {
  if (!s_camOn || s_camRaw) {
    TheCamera.ReleaseFreeCamAim();
    if (s_freeCamTook) {
      TheCamera.WorldViewerBeingUsed = s_freeCamWasOn;
      s_freeCamTook = false;
    }
    return;
  }
  if (!TheCamera.bFreeCamAim) {
    s_freeCamWasOn = TheCamera.WorldViewerBeingUsed;
    s_freeCamTook = true;
  }
  TheCamera.AimFreeCam(s_camPos, s_camYaw, s_camPitch, s_camFovOn, s_camFov);
}

// `video <width> <height> [fullscreen|windowed|borderless]`: the same call the
// Graphics Setup screen makes when a resolution or the screen format is chosen.
// The mode is found by its size, so the command says 1920 1080 rather than an
// index that only means something on the machine the list came from.
static void VideoCommand(const char *arg) {
  int width = 0, height = 0;
  char format[16] = "";

  if (sscanf(arg, "%d %d %15s", &width, &height, format) < 2) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: video needs <width> <height> "
         "[fullscreen|windowed|borderless]\n");
    return;
  }

  if (format[0] != '\0')
    FrontEndMenuManager.m_nPrefsWindowed =
        strcmp(format, "fullscreen") == 0 ? 0
        : strcmp(format, "borderless") == 0 ? 2
                                            : 1;

  int mode = -1;
  for (int i = 0; i < RwEngineGetNumVideoModes(); i++) {
    RwVideoMode vm;

    if (RwEngineGetVideoModeInfo(&vm, i) && (int)vm.width == width &&
        (int)vm.height == height) {
      mode = i;
      break;
    }
  }

  if (mode < 0) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: video %dx%d is not in the mode list (%d modes)\n", width,
         height, RwEngineGetNumVideoModes());
    return;
  }

  _psSelectScreenVM(mode);

  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: video %dx%d %s -> mode %d, client %dx%d windowed %d\n",
       width, height, format[0] ? format : "as set", mode, RsGlobal.width,
       RsGlobal.height, (int)FrontEndMenuManager.m_nPrefsWindowed);
}

static void CameraCommand(const char *arg) {
  // `cam player` is not a camera override: it moves the player and lets the
  // game's own camera do the looking, so it is its own command.
  if (strncmp(arg, "player ", 7) == 0) {
    PlayerViewCommand(arg + 7);
    return;
  }
  // everything below aims the camera itself: an override, or the plain orbit
  s_playerView = false;
  s_orbitView = false;

  if (strncmp(arg, "pos ", 4) == 0) {
    float x, y, z;
    if (sscanf(arg + 4, "%f %f %f", &x, &y, &z) == 3) {
      CameraSeed();
      s_camPos = CVector(x, y, z);
      s_orbitOn = false;
      AimFreeCamera();
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: cam pos %.2f %.2f %.2f (%s)\n", x, y, z,
           s_camRaw ? "matrix override" : "free camera");
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam pos needs x y z\n");
  } else if (strncmp(arg, "look ", 5) == 0) {
    float x, y, z;
    if (sscanf(arg + 5, "%f %f %f", &x, &y, &z) == 3) {
      CameraSeed();
      CVector d = CVector(x, y, z) - s_camPos;
      float len = d.Magnitude();
      if (len > 0.01f) {
        s_camYaw = RADTODEG(Atan2(d.x, d.y));
        s_camPitch = RADTODEG(Asin(Clamp(d.z / len, -1.0f, 1.0f)));
        s_orbitOn = false;
        AimFreeCamera();
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: cam look %.2f %.2f %.2f -> yaw %.1f pitch %.1f "
             "(%s)\n",
             x, y, z, s_camYaw, s_camPitch,
             s_camRaw ? "matrix override" : "free camera");
      } else
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: cam look is where the camera already is\n");
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam look needs x y z\n");
  } else if (strncmp(arg, "angle ", 6) == 0) {
    float yaw, pitch = s_camPitch;
    int n = sscanf(arg + 6, "%f %f", &yaw, &pitch);
    if (n >= 1) {
      if (s_camRaw && TheCamera.bFreeCam) {
        // the raw path with the FREE_CAM rotation camera on: it keeps its own
        // camera from where it stands, so the angle goes through the orbit
        // instead of the matrix
        if (!s_orbitOn) {
          ReportOrbit(&s_orbitYaw, &s_orbitPitch, &s_orbitDist);
          if (s_orbitDist < 2.0f)
            s_orbitDist = 2.0f + TheCamera.m_fPedZoomValueSmooth;
        }
        s_orbitYaw = yaw;
        s_orbitPitch = Clamp(pitch, -89.0f, 45.0f);
        s_orbitOn = true;
        s_camOn = false;
        s_camFovOn = false;
        AimFreeCamera();
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: cam angle yaw %.1f pitch %.1f via free cam orbit "
             "dist %.2f\n",
             s_orbitYaw, s_orbitPitch, s_orbitDist);
      } else {
        CameraSeed();
        s_camYaw = yaw;
        s_camPitch = Clamp(pitch, -89.0f, 89.0f);
        s_orbitOn = false;
        AimFreeCamera();
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam angle yaw %.1f pitch %.1f (%s)\n",
             s_camYaw, s_camPitch,
             s_camRaw ? "matrix override" : "free camera");
      }
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam angle needs yaw [pitch]\n");
  } else if (strncmp(arg, "rotate ", 7) == 0) {
    float dYaw, dPitch = 0.0f;
    int n = sscanf(arg + 7, "%f %f", &dYaw, &dPitch);
    if (n >= 1) {
      if (s_camRaw && TheCamera.bFreeCam) {
        if (!s_orbitOn) {
          ReportOrbit(&s_orbitYaw, &s_orbitPitch, &s_orbitDist);
          if (s_orbitDist < 2.0f)
            s_orbitDist = 2.0f + TheCamera.m_fPedZoomValueSmooth;
        }
        s_orbitYaw += dYaw;
        s_orbitPitch = Clamp(s_orbitPitch + dPitch, -89.0f, 45.0f);
        s_orbitOn = true;
        s_camOn = false;
        s_camFovOn = false;
        AimFreeCamera();
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: cam rotate %.1f %.1f -> yaw %.1f pitch %.1f via free "
             "cam orbit\n",
             dYaw, dPitch, s_orbitYaw, s_orbitPitch);
      } else {
        CameraSeed();
        s_camYaw += dYaw;
        s_camPitch = Clamp(s_camPitch + dPitch, -89.0f, 89.0f);
        s_orbitOn = false;
        AimFreeCamera();
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: cam rotate %.1f %.1f -> yaw %.1f pitch %.1f (%s)\n",
             dYaw, dPitch, s_camYaw, s_camPitch,
             s_camRaw ? "matrix override" : "free camera");
      }
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam rotate needs dyaw [dpitch]\n");
  } else if (strncmp(arg, "orbit ", 6) == 0) {
    float yaw, pitch, dist = 0.0f;
    int n = sscanf(arg + 6, "%f %f %f", &yaw, &pitch, &dist);
    if (n >= 2) {
      // Process_FollowPedWithMouse outranks the rotation camera in
      // CCam::Process (Cam.cpp:190), so while the mouse camera is on the
      // orbit's Source is ignored and the camera never moves. Take it over
      // for the duration of the orbit.
      if (CCamera::m_bUseMouse3rdPerson) {
        s_mouseCamWasOn = true;
        CCamera::m_bUseMouse3rdPerson = false;
        s_mouseCamStolen = true;
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: cam orbit: mouse camera off while the orbit runs\n");
      }
      if (!s_orbitOn || n < 3) {
        float curYaw, curPitch, curDist;
        ReportOrbit(&curYaw, &curPitch, &curDist);
        if (n < 3)
          dist = curDist >= 2.0f ? curDist
                                 : 2.0f + TheCamera.m_fPedZoomValueSmooth;
      }
      s_orbitYaw = yaw;
      s_orbitPitch = Clamp(pitch, -89.0f, 45.0f);
      s_orbitDist = Clamp(dist, 2.0f, OrbitMaxDist());
      s_orbitOn = true;
      s_camOn = false;
      s_camFovOn = false;
      AimFreeCamera();
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: cam orbit yaw %.1f pitch %.1f dist %.2f (free cam %s, "
           "mode %d, mouse cam %d)\n",
           s_orbitYaw, s_orbitPitch, s_orbitDist,
           TheCamera.bFreeCam ? "on" : "off",
           (int)TheCamera.Cams[TheCamera.ActiveCam].Mode,
           CCamera::m_bUseMouse3rdPerson ? 1 : 0);
      if (!TheCamera.bFreeCam)
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: cam orbit needs free cam on to take the picture\n");
      if (TheCamera.Cams[TheCamera.ActiveCam].Mode != CCam::MODE_FOLLOWPED)
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: cam orbit drives the follow-ped camera; mode is %d "
             "(the player must be on foot)\n",
             (int)TheCamera.Cams[TheCamera.ActiveCam].Mode);
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam orbit needs yaw pitch [dist]\n");
  } else if (strncmp(arg, "freecam ", 8) == 0) {
    bool on = strcmp(arg + 8, "on") == 0;
    if (on)
      TakeFreeCam();
    else {
      CCamera::m_bUseMouse3rdPerson = s_mouseCamWasOn;
      s_mouseCamStolen = false;
      s_orbitOn = false;
    }
    TheCamera.bFreeCam = on;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam freecam %s (mouse cam %s)\n",
         on ? "on" : "off", CCamera::m_bUseMouse3rdPerson ? "on" : "off");
  } else if (strncmp(arg, "raw ", 4) == 0) {
    // The opt-out from the free camera: the old matrix override, written after
    // CCamera::Process has run. Only for a test whose subject is the cull
    // itself; the pose is kept, so on and off are two pictures of one view.
    s_camRaw = strcmp(arg + 4, "off") != 0;
    AimFreeCamera();
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: cam raw %s: %s%s\n", s_camRaw ? "on" : "off",
         s_camRaw ? "the camera matrix is written after the game has processed "
                    "its camera"
                  : "the game's own free camera is aimed",
         s_camOn ? "" : " (no pose yet)");
  } else if (strncmp(arg, "fov ", 4) == 0) {
    float fov = (float)atof(arg + 4);
    if (fov > 1.0f && fov < 179.0f) {
      CameraSeed();
      s_camFovOn = true;
      s_camFov = fov;
      AimFreeCamera();
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam fov %.1f (%s)\n", fov,
           s_camRaw ? "matrix override" : "free camera");
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam fov needs degrees (1..179)\n");
  } else if (strcmp(arg, "off") == 0) {
    s_camOn = false;
    s_camFovOn = false;
    s_orbitOn = false;
    AimFreeCamera();
    if (s_mouseCamStolen) {
      CCamera::m_bUseMouse3rdPerson = s_mouseCamWasOn;
      s_mouseCamStolen = false;
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam off, mouse camera %s\n",
           CCamera::m_bUseMouse3rdPerson ? "back on" : "left off");
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam off\n");
  } else {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: cam pos x y z | cam look x y z | cam angle yaw [pitch] | "
         "cam rotate dyaw [dpitch] aim the game's free camera (Ctrl+B), so "
         "streaming, culling and LOD follow the view | cam raw on|off switches "
         "those commands to the matrix override, written after the game's "
         "camera is processed - only for a test of the cull itself | cam "
         "player x y z [yaw] [pitch] | cam orbit yaw pitch [dist] | "
         "cam freecam on|off | cam fov degrees | cam off\n");
  }
}

// The matrix override, for `cam raw on`: the game recomputes the camera every
// frame, so this is applied from Idle() once the game has finished with it and
// before anything is culled or drawn, exactly the values CCamera::Process would
// have written. By default the pose goes to the free camera instead, inside
// CCamera::Process; writing the matrix here as well would only fight it.
void TestBridgeCameraOverride(void) {
  Init();
  if (!s_enabled || !s_camOn || !s_camRaw || TheCamera.m_pRwCamera == nil)
    return;

  CVector fwd = AnglesToForward(s_camYaw, Clamp(s_camPitch, -89.5f, 89.5f));
  CVector right = CrossProduct(CVector(0.0f, 0.0f, 1.0f), fwd);
  right.Normalise();
  CVector up = CrossProduct(fwd, right);
  up.Normalise();

  CMatrix &m = TheCamera.GetMatrix();
  m.GetRight() = right;
  m.GetForward() = fwd;
  m.GetUp() = up;
  m.GetPosition() = s_camPos;

  // What CCamera::Process does to the renderware camera: the frame carries the
  // view, so the matrix alone would not move the picture.
  RwFrame *frame = RwCameraGetFrame(TheCamera.m_pRwCamera);
  *RwMatrixGetPos(RwFrameGetMatrix(frame)) = m.GetPosition();
  *RwMatrixGetAt(RwFrameGetMatrix(frame)) = m.GetForward();
  *RwMatrixGetUp(RwFrameGetMatrix(frame)) = m.GetUp();
  *RwMatrixGetRight(RwFrameGetMatrix(frame)) = m.GetRight();
  RwMatrixUpdate(RwFrameGetMatrix(frame));
  RwFrameUpdateObjects(frame);
  // Sound and the effects around the camera read this one.
  TheCamera.m_vecGameCamPos = s_camPos;

  if (s_camFovOn)
    CDraw::SetFOV(s_camFov);
}

// The free cam orbit: put the camera at the wanted angle around the ped and let
// Process_FollowPed_Rotation keep it there. Its own math, so the numbers agree:
//
//   Dist = Source - (target + 1.25);  Beta = GetATanOfXY(-Dist.x, -Dist.y)
//   Alpha = GetATanOfXY(GroundDist, -Dist.z)      (Beta 0 = east, HALFPI =
//   north)
//
// Source is therefore target + dist * (cos p cos b, cos p sin b, sin p), with b
// counted from +X (90 - bridge yaw) and p up. The 0.75 in the orbit's target is
// BaseOffset; the rotation camera adds m_fSyphonModeTargetZOffSet (0.5) on top
// of it for the angles, and takes BaseOffset off again for the direction it
// renders.
//
// `cam player` asks for the opposite thing: the angles are the direction the
// camera looks, not where it stands around the player. The engine reads Beta
// and Alpha off -Dist, which is the direction it looks in, so that view's
// Source is target - dist * forward. Its target is the ped plus the syphon
// offset alone (0.5, the height the rendered view is aimed at), which is what
// makes a requested pitch come out as that pitch.
static float OrbitMaxDist(void) {
  float max = 2.0f + TheCamera.m_fPedZoomValueSmooth;
  return max < 2.0f ? 2.0f : max;
}

static void ApplyCameraOrbit(void) {
  if (!s_orbitOn)
    return;
  CPed *ped = FindPlayerPed();
  if (ped == nil)
    return;

  CCam &cam = TheCamera.Cams[TheCamera.ActiveCam];
  float dist = Clamp(s_orbitDist, 2.0f, OrbitMaxDist());
  CVector target = ped->GetPosition();
  if (s_orbitView) {
    // where the game aims its own view: the ped's chest, not his feet
    target.z += 0.5f;
    cam.Source =
        target -
        dist * AnglesToForward(s_orbitYaw, Clamp(s_orbitPitch, -89.0f, 45.0f));
  } else {
    target.z += 0.75f; // BaseOffset, so the angles come out as asked
    float beta = DEGTORAD(90.0f - s_orbitYaw);
    float alpha = DEGTORAD(Clamp(s_orbitPitch, -89.0f, 45.0f));
    cam.Source = target + dist * CVector(Cos(alpha) * Cos(beta),
                                         Cos(alpha) * Sin(beta), Sin(alpha));
  }
  // the mode would smooth the angle back to "behind the player" otherwise
  cam.Rotating = false;
  cam.BetaSpeed = 0.0f;
  cam.AlphaSpeed = 0.0f;
}

// Where the orbit currently is, worked out from the free cam's own source so a
// run can check it got what it asked for. In the player's view the angles are
// the view's, so they are read back as the view's.
static void ReportOrbit(float *yaw, float *pitch, float *dist) {
  CPed *ped = FindPlayerPed();
  CCam &cam = TheCamera.Cams[TheCamera.ActiveCam];
  *yaw = 0.0f;
  *pitch = 0.0f;
  *dist = 0.0f;
  if (ped == nil)
    return;
  CVector target = ped->GetPosition();
  target.z += s_orbitView ? 0.5f : 0.75f;
  CVector d = cam.Source - target;
  float len = d.Magnitude();
  if (len < 0.001f)
    return;
  *dist = len;
  *yaw = s_orbitView ? RADTODEG(Atan2(-d.x, -d.y))
                     : 90.0f - RADTODEG(Atan2(d.y, d.x));
  *pitch = RADTODEG(Asin(Clamp((s_orbitView ? -d.z : d.z) / len, -1.0f, 1.0f)));
  while (*yaw >= 360.0f)
    *yaw -= 360.0f;
  while (*yaw < 0.0f)
    *yaw += 360.0f;
}

// ---------------------------------------------------------------- vehicles

// Heading in the bridge's convention (degrees, 0 = +Y, clockwise), which is the
// opposite sign of the engine's own CPlaceable heading, whose forward is
// (-sin, cos). One convention for the camera, a walk and a car.
static float BridgeHeadingFromForward(const CVector &f) {
  return RADTODEG(Atan2(f.x, f.y));
}

static float VehicleHeading(CVehicle *veh) {
  if (veh == nil)
    return 0.0f;
  return BridgeHeadingFromForward(veh->GetForward());
}

static void ApplyHeading(CPlaceable *placeable, float heading) {
  placeable->SetHeading(-DEGTORAD(heading));
}

// Where a teleport lands, the render interpolation has to agree. The tick loop
// restores a moving entity's matrix from the pose it simulated last tick
// (InterpSnapshotPrev, for the blending), which silently undoes a Teleport that
// ran a moment earlier in the same frame: the ped ends up back where he was.
// Moving the snapshot along with the entity keeps the teleport.
static void TeleportAndForgetInterp(CEntity *ent, const CVector &pos) {
  if (ent == nil)
    return;
  if (ent->IsPed())
    ((CPed *)ent)->Teleport(pos);
  else if (ent->IsVehicle())
    ((CVehicle *)ent)->SetPosition(pos);
  else
    ((CPlaceable *)ent)->SetPosition(pos);

  CPhysical *phys = (CPhysical *)ent;
  phys->m_renderBlended = false;
  phys->m_curMatrix.CopyOnlyMatrix(phys->GetMatrix());
  phys->m_hasCurMatrix = true;
  phys->m_prevMatrix.CopyOnlyMatrix(phys->GetMatrix());
  phys->m_prevMatrixValid = true;
}

// Any vehicle whose driver is the player, by handle, as text. There is only
// ever meant to be one; two is the bug that leaves the old car answering the
// pad after a second spawn.
static int CollectPlayerVehicles(int *handles, int max) {
  CPed *ped = FindPlayerPed();
  CVehiclePool *pool = CPools::GetVehiclePool();
  int found = 0;
  if (ped == nil || pool == nil)
    return 0;
  for (int i = 0; i < pool->GetSize(); i++) {
    CVehicle *v = pool->GetSlot(i);
    if (v == nil || v->pDriver != ped)
      continue;
    if (found < max)
      handles[found] = pool->GetIndex(v);
    found++;
  }
  return found;
}

// The player out of whatever he is sitting in, now. This is the same sequence
// the WARP_CHAR_FROM_CAR_TO_COORD opcode runs (CPed::RemoveInCarAnims, the
// seat, the in-car animation, the idle blend, then a place on the ground beside
// the door) rather than OBJECTIVE_LEAVE_CAR, because every caller here has to
// know in the same command that the seat is free: the objective path leaves the
// ped as the driver for a second or more, and a spawn that runs in between
// leaves two cars under the pad, which is exactly the bug this fixes.
static bool LeaveVehicleNow(void) {
  CPed *ped = FindPlayerPed();
  if (ped == nil)
    return false;
  CVehicle *veh = ped->bInVehicle ? ped->m_pMyVehicle : nil;
  if (veh == nil)
    return false;

  if (veh->pDriver == ped) {
    veh->RemoveDriver();
    veh->SetStatus(STATUS_ABANDONED);
    veh->bEngineOn = false;
    veh->bIsHandbrakeOn = true;
    veh->AutoPilot.m_nCruiseSpeed = 0;
    veh->SetMoveSpeed(0.0f, 0.0f, -0.00001f);
    veh->SetTurnSpeed(0.0f, 0.0f, 0.0f);
  } else
    veh->RemovePassenger(ped);

  if (ped->m_vehDoor != 0 && (ped->GetPedState() == PED_EXIT_CAR ||
                              ped->GetPedState() == PED_DRAG_FROM_CAR)) {
    // he was already half way out: close the door behind him
    uint8 flags = CAR_DOOR_FLAG_LF;
    if (veh->IsBike())
      flags = CAR_DOOR_FLAG_LF | CAR_DOOR_FLAG_RF;
    else if (veh->m_nNumMaxPassengers == 0)
      flags = CAR_DOOR_FLAG_LF | CAR_DOOR_FLAG_LR;
    veh->m_nGettingOutFlags &= ~flags;
    veh->ProcessOpenDoor(ped->m_vehDoor, ANIM_STD_NUM, 0.0f);
  }

  ped->RemoveInCarAnims();
  ped->bInVehicle = false;
  ped->m_pMyVehicle = nil;
  ped->m_carInObjective = nil;
  ped->SetPedState(PED_IDLE);
  ped->m_nLastPedState = PED_NONE;
  ped->bUsesCollision = true;
  ped->SetMoveSpeed(0.0f, 0.0f, 0.0f);
  ped->SetTurnSpeed(0.0f, 0.0f, 0.0f);
  ped->ReplaceWeaponWhenExitingVehicle();
  if (ped->m_pVehicleAnim)
    ped->m_pVehicleAnim->blendDelta = -1000.0f;
  ped->m_pVehicleAnim = nil;
  ped->m_vehDoor = 0;
  ped->SetObjective(OBJECTIVE_NONE);
  ped->RestartNonPartialAnims();
  ped->SetMoveState(PEDMOVE_NONE);
  CAnimManager::BlendAnimation(ped->GetClump(), ped->m_animGroup, ANIM_STD_IDLE,
                               1000.0f);

  // Beside the driver's door, on the ground. GetRight is the car's left in
  // this engine, so either side of the car is out of it.
  CVector pos = veh->GetPosition() + veh->GetRight() * 1.6f;
  pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y) +
          ped->GetDistanceFromCentreOfMassToBaseOfModel();
  ped->Teleport(pos);
  CTheScripts::ClearSpaceForMissionEntity(pos, ped);
  TeleportAndForgetInterp(ped, ped->GetPosition());

  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: player out of vehicle %d at %.1f %.1f %.1f\n",
       CPools::GetVehiclePool()->GetIndex(veh), pos.x, pos.y, pos.z);
  return true;
}

// Takes the test vehicle out of the world and the pool. Safe to call when
// there is none, and safe to repeat: s_veh is cleared either way.
static bool DeleteTestVehicle(void) {
  CPed *ped = FindPlayerPed();
  if (s_veh == nil)
    return false;
  if (!IsVehiclePointerValid(s_veh)) {
    s_veh = nil;
    return false;
  }
  // the ped cannot be left holding a reference to a car that is about to go
  if (ped != nil && ped->bInVehicle && ped->m_pMyVehicle == s_veh)
    LeaveVehicleNow();
  if (s_veh->pDriver != nil) {
    // somebody else is driving it: drop the seat first
    s_veh->pDriver->SetObjective(OBJECTIVE_NONE);
    s_veh->RemoveDriver();
  }
  int handle = CPools::GetVehiclePool()->GetIndex(s_veh);
  CWorld::Remove(s_veh);
  delete s_veh;
  s_veh = nil;
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: vehicle %d deleted\n", handle);
  return true;
}

// Puts a vehicle under the player, or where it was asked to be. The road side
// of this is what the script opcode does: choose the class from the model, add
// it to the world, then warp the ped in, so the car can be driven by the pad.
//
// There is only ever one controlled vehicle: the player is taken out of
// whatever he is sitting in and the previous test vehicle is deleted first, so
// a second spawn cannot leave the old car with the player still as its driver.
static void SpawnVehicle(const char *name, bool placed, CVector place,
                         float heading) {
  int model = FindModel(name);
  if (model < 0) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: no model called %s\n", name);
    return;
  }
  CPed *ped = FindPlayerPed();
  if (ped == nil)
    return;

  CStreaming::RequestModel(model, STREAMFLAGS_DONT_REMOVE);
  CStreaming::LoadAllRequestedModels(false);
  if (!CStreaming::HasModelLoaded(model)) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: model %d did not load\n", model);
    return;
  }

  LeaveVehicleNow();
  DeleteTestVehicle();

  if (!placed) {
    place = ped->GetPosition();
    heading = BridgeHeadingFromForward(ped->GetForward());
  }

  CVehicle *veh;
  if (CModelInfo::IsBoatModel(model)) {
    veh = new CBoat(model, MISSION_VEHICLE);
  } else if (CModelInfo::IsBikeModel(model)) {
    veh = new CBike(model, MISSION_VEHICLE);
    ((CBike *)veh)->bIsStanding = true;
  } else
    veh = new CAutomobile(model, MISSION_VEHICLE);

  veh->SetPosition(place);
  ApplyHeading(veh, heading);
  veh->bIsLocked = false;
  CWorld::Add(veh);
  // WarpPedIntoCar only takes the driver seat when the objective says so;
  // without it the ped sits in a car that has no driver and never moves.
  ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, veh);
  ped->WarpPedIntoCar(veh);
  veh->bIsHandbrakeOn = false;
  s_veh = veh;
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: %s spawned at %.1f %.1f %.1f heading %.1f\n", name, place.x,
       place.y, place.z, heading);
}

// Put the player in the test vehicle, out of anything else first.
static void EnterTestVehicle(void) {
  CPed *ped = FindPlayerPed();
  if (ped == nil) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh enter: no player\n");
    return;
  }
  CVehicle *veh = s_veh;
  if (veh == nil || !IsVehiclePointerValid(veh)) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh enter: no test vehicle\n");
    return;
  }
  if (ped->bInVehicle && ped->m_pMyVehicle == veh) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh enter: already in %d\n",
         CPools::GetVehiclePool()->GetIndex(veh));
    return;
  }
  LeaveVehicleNow();
  ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, veh);
  ped->WarpPedIntoCar(veh);
  veh->bIsHandbrakeOn = false;
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh enter %d now driven by the player\n",
       CPools::GetVehiclePool()->GetIndex(veh));
}

// veh autopilot <x> <y> [speed] | veh autopilot off
static void AutopilotCommand(const char *arg) {
  CVehicle *veh = TargetVehicle();
  if (strcmp(arg, "off") == 0) {
    s_autoActive = false;
    s_autoDone = false;
    s_autoResult = AUTO_CANCELLED;
    if (veh != nil) {
      veh->AutoPilot.m_nCruiseSpeed = 0;
      veh->AutoPilot.m_nCarMission = MISSION_STOP_FOREVER;
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh autopilot off, %d stopped (the AI driver stays "
           "parked)\n",
           CPools::GetVehiclePool()->GetIndex(veh));
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh autopilot off, no vehicle\n");
    return;
  }

  float x, y, speed = 20.0f;
  int n = sscanf(arg, "%f %f %f", &x, &y, &speed);
  if (n < 2) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh autopilot needs x y [speed] or off\n");
    return;
  }
  if (veh == nil) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh autopilot: no vehicle\n");
    return;
  }

  // The tests want the car to arrive, so a player in the seat is taken out
  // instead of refusing: the AI cannot drive a car the pad is steering.
  CPed *ped = FindPlayerPed();
  if (ped != nil && ped->bInVehicle && ped->m_pMyVehicle == veh) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh autopilot: taking the player out first\n");
    LeaveVehicleNow();
  }
  // A test vehicle is not a RANDOM_VEHICLE, so CVehicle::SetUpDriver refuses to
  // put a ped in it. Ask CPopulation directly, and do the bookkeeping
  // SetUpDriver would have done, so the car is driven by a real NPC.
  if (veh->pDriver == nil) {
    CPed *driver = CPopulation::AddPedInCar(veh, true);
    if (driver != nil) {
      driver->m_pMyVehicle = veh;
      veh->RegisterReference((CEntity **)&driver->m_pMyVehicle);
      driver->bInVehicle = true;
      driver->SetPedState(PED_DRIVING);
      veh->pDriver = driver;
      veh->RegisterReference((CEntity **)&veh->pDriver);
    }
    s_autoDriver = driver ? CPools::GetPedPool()->GetIndex(driver) : -1;
    if (driver == nil)
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh autopilot: no ped available, the car drives on the "
           "mission AI alone\n");
  } else
    s_autoDriver = CPools::GetPedPool()->GetIndex(veh->pDriver);

  // Drive to a place on the road graph, not to a coords that may be halfway
  // up a wall. The engine's car AI joins the car to the road system but aims
  // at exactly what it is handed, so an off-road point leaves it circling a
  // block or stalling short. Snap the request to the closest car path node,
  // widening the search until a road is found: "near the target" is what the
  // callers mean, and a target on a beach has no node next to it.
  CVector requested(x, y, veh->GetPosition().z);
  CVector target = requested;
  int32 node = -1;
  float radius = 40.0f;
  for (; radius <= 400.0f; radius *= 4.0f) {
    node = ThePaths.FindNodeClosestToCoors(requested, PATH_CAR, radius, true);
    if (node >= 0)
      break;
  }
  if (node >= 0) {
    CVector nodeCoors = ThePaths.FindNodeCoorsForScript(node);
    target = nodeCoors;
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh autopilot: %.1f %.1f snapped to car node %d at %.1f "
         "%.1f %.1f "
         "within %.0f m\n",
         x, y, node, nodeCoors.x, nodeCoors.y, nodeCoors.z, radius);
  } else
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh autopilot: no car path node within 400 m of %.1f "
         "%.1f, "
         "driving at the coords as given\n",
         x, y);

  s_autoTarget = target;
  s_autoSpeed = Clamp(speed, 5.0f, 40.0f);
  s_autoActive = true;
  s_autoDone = false;
  s_autoResult = AUTO_DRIVING;
  s_autoStart = CTimer::GetTimeInMilliseconds();
  s_autoBest = (veh->GetPosition() - s_autoTarget).Magnitude2D();
  s_autoBestTime = s_autoStart;
  s_veh = veh;
  veh->bIsHandbrakeOn = false;
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: veh autopilot %d to %.1f %.1f at %.0f m/s, driver %d, %.0f "
       "m away\n",
       CPools::GetVehiclePool()->GetIndex(veh), x, y, s_autoSpeed, s_autoDriver,
       (veh->GetPosition() - s_autoTarget).Magnitude2D());
}

// Back to showroom condition where it stands: damage, fire, tyres, doors.
static void RepairVehicle(void) {
  CVehicle *veh = TargetVehicle();
  if (veh == nil) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh repair: no vehicle\n");
    return;
  }
  if (veh->IsCar())
    ((CAutomobile *)veh)->Fix();
  else if (veh->IsBike())
    ((CBike *)veh)->Fix();
  veh->m_fHealth = 1000.0f;
  veh->bIsDamaged = false;
  veh->bEngineOn = true;
  veh->bIsDrowning = false;
  veh->bTyresDontBurst = s_vehInvuln;
  if (veh->GetStatus() == STATUS_WRECKED || veh->GetStatus() == STATUS_SIMPLE)
    veh->SetStatus(STATUS_PHYSICS);
  veh->ExtinguishCarFire();
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh repair %d health %.0f\n",
       CPools::GetVehiclePool()->GetIndex(veh), veh->m_fHealth);
}

// Stand still, and let go of every held input: a stopped car must not creep.
static void StopVehicle(void) {
  CVehicle *veh = TargetVehicle();
  s_vehSpeedHold = false;
  s_vehDrive = false;
  if (veh == nil) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh stop: no vehicle\n");
    return;
  }
  veh->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
  veh->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
  veh->m_fGasPedal = 0.0f;
  veh->m_fBrakePedal = 0.0f;
  veh->m_fSteerAngle = 0.0f;
  veh->m_fSteerInput = 0.0f;
  veh->AutoPilot.m_nCruiseSpeed = 0;
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh stop %d speed %.2f\n",
       CPools::GetVehiclePool()->GetIndex(veh),
       veh->GetSpeed().Magnitude() / SPEED_UNITS);
}

static void InvulnVehicle(void) {
  CVehicle *veh = TargetVehicle();
  if (veh == nil) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh invuln: no vehicle\n");
    return;
  }
  // bCanBeDamaged is the flag CVehicle::InflictDamage asks first; the proof
  // bits cover the paths that go around it. Collision damage writes m_fHealth
  // directly, so the hold in ApplyVehicleHold puts it back every frame.
  veh->bCanBeDamaged = !s_vehInvuln;
  veh->bBulletProof = s_vehInvuln;
  veh->bFireProof = s_vehInvuln;
  veh->bExplosionProof = s_vehInvuln;
  veh->bMeleeProof = s_vehInvuln;
  veh->bTyresDontBurst = s_vehInvuln;
  if (s_vehInvuln)
    veh->m_fHealth = 1000.0f;
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh invuln %s health %.0f\n",
       s_vehInvuln ? "on" : "off", veh->m_fHealth);
}

static void ReportVehicle(void) {
  CVehicle *veh = TargetVehicle();
  CPed *ped = FindPlayerPed();
  int handles[4];
  int drivers = CollectPlayerVehicles(handles, 4);
  if (veh == nil) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh info: no vehicle\n");
    return;
  }
  CVector pos = veh->GetPosition();
  CBaseModelInfo *mi = CModelInfo::GetModelInfo(veh->GetModelIndex());
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: veh info %d model %s pos %.2f %.2f %.2f heading %.1f "
       "speed %.2f forwardSpeed %.2f groundSpeed %.2f health %.0f inWater %d "
       "upZ %.2f status %d invuln %d\n",
       CPools::GetVehiclePool()->GetIndex(veh), mi ? mi->GetModelName() : "?",
       pos.x, pos.y, pos.z, VehicleHeading(veh),
       veh->GetSpeed().Magnitude() / SPEED_UNITS,
       DotProduct(veh->GetSpeed(), veh->GetForward()) / SPEED_UNITS,
       s_vehGroundSpeed, veh->m_fHealth, veh->bIsInWater ? 1 : 0,
       veh->GetUp().z, (int)veh->GetStatus(), s_vehInvuln ? 1 : 0);

  // The player's own seat, and every vehicle that thinks it has him as the
  // driver: more than one is the bug, so it is named here too.
  CVehicle *mine = ped && ped->bInVehicle ? ped->m_pMyVehicle : nil;
  char list[64] = "";
  for (int i = 0; i < drivers && i < 4; i++) {
    size_t used = strlen(list);
    snprintf(list + used, sizeof(list) - used, "%s%d", i ? "," : "",
             handles[i]);
  }
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: veh info driver %d model %s drivenCount %d [%s]%s\n",
       mine ? CPools::GetVehiclePool()->GetIndex(mine) : -1,
       mine && CModelInfo::GetModelInfo(mine->GetModelIndex())
           ? CModelInfo::GetModelInfo(mine->GetModelIndex())->GetModelName()
           : "-",
       drivers, list, drivers > 1 ? " two controlled vehicles!" : "");
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: veh autopilot active %d result %s target %.1f %.1f "
       "distance %.1f mission %d cruise %d\n",
       s_autoActive ? 1 : 0, AutoResultName(s_autoResult), s_autoTarget.x,
       s_autoTarget.y, (veh->GetPosition() - s_autoTarget).Magnitude2D(),
       (int)veh->AutoPilot.m_nCarMission, (int)veh->AutoPilot.m_nCruiseSpeed);
}

// The engine's own driving AI, once a frame: GetCarToGoToCoors keeps the target
// in the autopilot and joins the car to the road graph on the first call, so
// the bridge only has to hold the cruise speed and watch the distance.
static void ApplyAutopilot(void) {
  if (!s_autoActive)
    return;
  CVehicle *veh = s_veh;
  if (veh == nil || !IsVehiclePointerValid(veh)) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh autopilot: the vehicle is gone\n");
    s_autoActive = false;
    s_autoResult = AUTO_CANCELLED;
    return;
  }
  if (veh->GetStatus() == STATUS_WRECKED || veh->m_fHealth <= 0.0f) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh autopilot: the vehicle was destroyed\n");
    s_autoActive = false;
    s_autoResult = AUTO_DESTROYED;
    return;
  }

  if (s_autoDone) {
    // done: stop, and say so once the wheels have actually stopped
    veh->AutoPilot.m_nCruiseSpeed = 0;
    veh->AutoPilot.m_nCarMission = MISSION_STOP_FOREVER;
    if (veh->GetSpeed().Magnitude() / SPEED_UNITS < 0.5f) {
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh autopilot %s %d at %.1f %.1f after %u ms\n",
           AutoResultName(s_autoResult),
           CPools::GetVehiclePool()->GetIndex(veh), veh->GetPosition().x,
           veh->GetPosition().y, CTimer::GetTimeInMilliseconds() - s_autoStart);
      s_autoActive = false;
    }
    return;
  }

  float dist = CCarAI::GetCarToGoToCoors(veh, &s_autoTarget);
  // GetCarToGoToCoors sets its own 20 on the first call, so this comes after
  veh->AutoPilot.m_nCruiseSpeed = (uint8)Clamp(s_autoSpeed, 5.0f, 40.0f);
  veh->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
  veh->AutoPilot.m_bIgnorePathfinding = false;
  // Arrived inside 8 m, or close and going nowhere: the last metres of an
  // off-road destination can be blocked, and a car circling a block for ever is
  // worse for a test than one that stops 20 m short and says so.
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (dist < s_autoBest - 1.0f) {
    s_autoBest = dist;
    s_autoBestTime = now;
  }
  if (dist < 8.0f) {
    s_autoDone = true;
    s_autoResult = AUTO_ARRIVED;
  } else if (dist < 25.0f && now - s_autoBestTime > 5000) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh autopilot stopping %.1f m short, no progress for 5 "
         "s\n",
         dist);
    s_autoDone = true;
    s_autoResult = AUTO_STOPPED_SHORT;
  } else if (now - s_autoBestTime > 8000 &&
             veh->GetSpeed().Magnitude() / SPEED_UNITS < 1.0f) {
    // blocked (a jam, a dead end, a wall): stop where it is and say so, a
    // test should not sit waiting for a car that will never move again
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh autopilot stalled %.1f m from the target, stopping\n",
         dist);
    s_autoDone = true;
    s_autoResult = AUTO_STALLED;
  }
}

// The speed hold and the invuln hold: both are things the game would undo on
// the next tick, so they are written back once a frame.
static void ApplyVehicleHold(void) {
  CVehicle *veh = TargetVehicle();
  if (veh == nil)
    return;

  if (s_vehSpeedHold) {
    // Along its heading, at the requested speed, and on the heading it was
    // given: a car pushed by its body alone would spin its wheels and slide,
    // so the yaw is pinned until the hold ends. z is left alone so a bump
    // still lifts the car instead of pinning it to the road.
    ApplyHeading(veh, s_vehSpeedHeading);
    veh->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
    CVector f = AnglesToForward(s_vehSpeedHeading, 0.0f);
    float v = s_vehSpeed / SPEED_UNITS;
    veh->SetMoveSpeed(f.x * v, f.y * v, veh->GetMoveSpeed().z);
  }

  if (s_vehInvuln) {
    if (veh->m_fHealth < 1000.0f)
      veh->m_fHealth = 1000.0f;
    if (veh->GetStatus() == STATUS_WRECKED)
      veh->SetStatus(STATUS_PHYSICS);
    // Upside down: rebuild a level matrix from where it is and where it
    // points, and lift it out of whatever it landed in.
    if (veh->GetUp().z < 0.0f) {
      CVector f = veh->GetForward();
      veh->SetHeading(Atan2(-f.x, f.y));
      veh->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
      veh->m_vecMoveSpeed.z = 0.0f;
      CVector pos = veh->GetPosition();
      pos.z += 0.5f;
      veh->SetPosition(pos);
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh invuln put %d back on its wheels\n",
           CPools::GetVehiclePool()->GetIndex(veh));
    }
  }
}

// The frontend as text: which page, which row, and what every row says. The
// rows are read from the same screen the frontend draws, and a dynamic row is
// asked for its own text.
static void MenuDump(void) {
  int modsPage = -1;
#ifdef CUSTOM_FRONTEND_OPTIONS
  modsPage = MENUPAGE_MODS;
#endif
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: menu active=%d loaded=%d screen=%d option=%d mods=%d\n",
       (int)FrontEndMenuManager.m_bMenuActive,
       (int)!FrontEndMenuManager.m_bGameNotLoaded,
       FrontEndMenuManager.m_nCurrScreen, FrontEndMenuManager.m_nCurrOption,
       modsPage);

#ifdef CUSTOM_FRONTEND_OPTIONS
  CMenuScreenCustom &screen = aScreens[FrontEndMenuManager.m_nCurrScreen];
  for (int i = 0; i < NUM_MENUROWS; i++) {
    CMenuScreenCustom::CMenuEntry &e = screen.m_aEntries[i];
    if (e.m_Action == MENUACTION_NOTHING)
      break;

    // A dynamic row has two texts: the label on the left, which is the
    // ordinary entry text, and the value the draw function returns for the
    // right. The mods page puts the mod name on the left, so printing only
    // the value lost it.
    char label[96] = "";
    wchar *lw = TheText.Get(e.m_EntryName);
    if (lw != nil)
      strncpy(label, UnicodeToAscii(lw), sizeof(label) - 1);

    char value[96] = "";
    if (e.m_Action == MENUACTION_CFO_DYNAMIC && e.m_CFODynamic &&
        e.m_CFODynamic->drawFunc) {
      bool disabled = false;
      wchar *w = e.m_CFODynamic->drawFunc(
          &disabled, i == FrontEndMenuManager.m_nCurrOption);
      if (w != nil)
        strncpy(value, UnicodeToAscii(w), sizeof(value) - 1);
    }
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge:   %2d  %-18s %-18s  action=%d slot=%d at %d,%d%s\n", i,
         label, value, e.m_Action, e.m_SaveSlot, (int)e.m_X, (int)e.m_Y,
         i == FrontEndMenuManager.m_nCurrOption ? "  <-" : "");
  }
#endif
}

// The pause menu map's own view, written directly: the wheel that normally
// zooms it belongs to the radio first, so a test that wants an exact zoom
// level asks for it here instead of counting notches.
static void MapCommand(const char *arg) {
  if (strncmp(arg, "zoom ", 5) == 0) {
    float size = (float)atof(arg + 5);
    if (size > 0.0f)
      FrontEndMenuManager.m_fMapSize = size;
  } else if (strncmp(arg, "centre ", 7) == 0 ||
             strncmp(arg, "center ", 7) == 0) {
    float x, y;
    if (sscanf(arg + 7, "%f %f", &x, &y) == 2) {
      FrontEndMenuManager.m_fMapWorldX = x;
      FrontEndMenuManager.m_fMapWorldY = y;
    }
  }

  float pixelsPerUnit = 2.0f * FrontEndMenuManager.m_fMapSize / 4000.0f;
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: map screen=%d centre=%.1f %.1f size=%.1f ppu=%.4f\n",
       FrontEndMenuManager.m_nCurrScreen, FrontEndMenuManager.m_fMapWorldX,
       FrontEndMenuManager.m_fMapWorldY, FrontEndMenuManager.m_fMapSize,
       pixelsPerUnit);
}

// The route to the marker, and what the radar made of it. The marker is set
// with the pause map's right button in the game, which a test has no mouse for,
// so it is set from here; the report reads back the route the radar drew last
// frame, including how long the draw took.
static void GpsCommand(const char *arg) {
  if (strncmp(arg, "marker ", 7) == 0) {
    float x, y;
    if (sscanf(arg + 7, "%f %f", &x, &y) == 2) {
      // the toggle removes a marker rather than moving it
      if (CRadar::TargetMarkerId != -1)
        CRadar::ToggleTargetMarker(CRadar::TargetMarkerPos.x,
                                   CRadar::TargetMarkerPos.y);
      CRadar::ToggleTargetMarker(x, y);
      CGps::Update();
    }
  } else if (strcmp(arg, "clear") == 0) {
    if (CRadar::TargetMarkerId != -1)
      CRadar::ToggleTargetMarker(CRadar::TargetMarkerPos.x,
                                 CRadar::TargetMarkerPos.y);
    CGps::Clear();
  } else if (strcmp(arg, "reset") == 0) {
    CGps::ms_fDrawTotalMs = 0.0f;
    CGps::ms_nDrawFrames = 0;
  }

  const CVector &player = FindPlayerCentreOfWorld_NoSniperShift();
  CVector2D playerRadar, markerRadar;
  CRadar::TransformRealWorldPointToRadarSpace(playerRadar,
                                              CVector2D(player.x, player.y));
  CRadar::TransformRealWorldPointToRadarSpace(
      markerRadar,
      CVector2D(CRadar::TargetMarkerPos.x, CRadar::TargetMarkerPos.y));
  CRadar::LimitRadarPoint(markerRadar);

  const float average =
      CGps::ms_nDrawFrames > 0
          ? CGps::ms_fDrawTotalMs / (float)CGps::ms_nDrawFrames
          : 0.0f;

  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: gps enabled=%d marker=%d target=%.1f %.1f nodes=%d "
       "points=%d vertices=%d "
       "ms=%.4f avg=%.4f frames=%u playerRadar=%.3f %.3f markerRadar=%.3f %.3f "
       "range=%.1f\n",
       (int)CGps::ms_bEnabled, (int)CRadar::TargetMarkerId,
       CRadar::TargetMarkerPos.x, CRadar::TargetMarkerPos.y,
       (int)CGps::ms_nNodes, (int)CGps::ms_nDrawPoints,
       (int)CGps::ms_nDrawVertices, CGps::ms_fDrawLastMs, average,
       CGps::ms_nDrawFrames, playerRadar.x, playerRadar.y, markerRadar.x,
       markerRadar.y, CRadar::m_radarRange);
}

// Held buttons: a command sets one of these, and every frame it is written to
// PCTempKeyState again. That is how the game is driven somewhere without a
// keyboard on the other end - PCTempKeyState is cleared by every UpdatePads, so
// a single press only moves for one frame.
static bool s_holdForward, s_holdLeft, s_holdRight;

static void ApplyHeldInput(void) {
  CPad *pad = CPad::GetPad(0);
  if (s_holdForward)
    pad->PCTempKeyState.Cross = 255;
  if (s_holdLeft)
    pad->PCTempKeyState.LeftStickX = -32767;
  if (s_holdRight)
    pad->PCTempKeyState.LeftStickX = 32767;

  // Walking. The pad is camera relative: the game turns the stick into a
  // world direction with TheCamera.Orientation, so the wanted direction is
  // split over the camera's own forward and right vectors. Orientation is the
  // engine's heading of the gameplay camera (forward = (-sin, cos)), and it is
  // not what a camera override changes - the ped keeps walking the same way.
  if (s_pedWalk) {
    float co = TheCamera.Orientation;
    CVector fwd(-Sin(co), Cos(co), 0.0f);
    CVector right(fwd.y, -fwd.x, 0.0f);
    CVector want = AnglesToForward(s_pedWalkHeading, 0.0f);
    pad->PCTempKeyState.LeftStickX =
        (int16)Clamp(-DotProduct(want, right) * 32767.0f, -32767.0f, 32767.0f);
    pad->PCTempKeyState.LeftStickY =
        (int16)Clamp(DotProduct(want, fwd) * 20000.0f, -32767.0f, 32767.0f);
  }

  // Driving. Cross is accelerate and Square brake in every pad mode the game
  // ships (CPad::GetAccelerate/GetBrake read NewState, which UpdatePads fills
  // from PCTempKeyState and clears - writing NewState here would be wiped),
  // so they cannot carry a magnitude; the steering axis can, and does.
  if (s_vehDrive) {
    if (s_vehThrottle > 0.0f)
      pad->PCTempKeyState.Cross = 255;
    if (s_vehThrottle < 0.0f || s_vehBrake > 0.0f)
      pad->PCTempKeyState.Square = 255;
    pad->PCTempKeyState.LeftStickX =
        (int16)Clamp(s_vehSteer * 32767.0f, -32767.0f, 32767.0f);
  }
  if (s_vehHandbrake) {
    pad->PCTempKeyState.RightShoulder1 = 255;
    CVehicle *veh = TargetVehicle();
    if (veh != nil)
      veh->bIsHandbrakeOn = true;
  }
}

// One frame of a virtual button. CPad::UpdatePads folds PCTempKeyState into
// NewState and clears it again, so the frontend sees a clean just-down and the
// press does not repeat.
static void MenuKey(const char *name) {
  CPad *pad = CPad::GetPad(0);
  if (strcmp(name, "down") == 0)
    pad->PCTempKeyState.DPadDown = 255;
  else if (strcmp(name, "up") == 0)
    pad->PCTempKeyState.DPadUp = 255;
  else if (strcmp(name, "left") == 0)
    pad->PCTempKeyState.DPadLeft = 255;
  else if (strcmp(name, "right") == 0)
    pad->PCTempKeyState.DPadRight = 255;
  else if (strcmp(name, "select") == 0)
    pad->PCTempKeyState.Cross = 255;
  else if (strcmp(name, "back") == 0)
    pad->PCTempKeyState.Circle = 255;
  else if (strcmp(name, "start") == 0)
    pad->PCTempKeyState.Start = 255;
  else {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: no menu key called %s\n", name);
    return;
  }
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: menu key %s\n", name);
}

// One line per pool: how much is in use, how far the pool has grown, what the
// reserve allows, and how many fully free pages a trim could return right now.
template <typename P> static void PrintPool(const char *name, P *pool) {
  if (pool == nil)
    return;
  LOGD(LOGCAT_TESTBRIDGE,
       "pools: %-11s used %6d  size %6d  cap %7d  free pages %d\n", name,
       pool->GetNoOfUsedSpaces(), pool->GetSize(), pool->GetCapacity(),
       pool->GetNumFreePages());
}

// Select a story and ask the game to restart into it: the same two steps the
// frontend takes when a new game is started.
static void StartStory(const char *name) {
  // A story is a new game, and a new game re-initialises the whole level,
  // which only the frontend state does (the skeleton calls InitialiseGame
  // from there). From inside a running game the restart flag tears the world
  // down but nothing builds it again, and the next rendered frame crashes in
  // the water or the hud. Say so instead of crashing.
  if (gGameState != GS_FRONTEND) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: story %s: start a story from the main menu (or use the "
         "menu's New Game)\n",
         name);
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
  if (gGameState == GS_PLAYING_GAME)
    FrontEndMenuManager.m_bWantToLoad = true;
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: story %s\n", name);
}

// One Lua chunk from the harness, as it is: the constant chunks (a loop that
// formats its own output) have `%` in them, and passing one through a printf
// format would read arguments that were never given.
static void RunScript(const char *chunk) {
  if (!CLuaVM::RunString(chunk, "bridge", "bridge"))
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: lua failed: %s\n", chunk);
}

// One Lua chunk from the harness with a printf format, for the things the
// bridge does not name.
static void RunLua(const char *format, ...) {
  char chunk[512];
  va_list args;
  va_start(args, format);
  vsnprintf(chunk, sizeof(chunk), format, args);
  va_end(args);
  if (!CLuaVM::RunString(chunk, "bridge", "bridge"))
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: lua failed: %s\n", chunk);
}

// veh <what> ...: spawn, repair, stop, speed, drive, handbrake, invuln, info.
static void VehicleCommand(const char *arg) {
  if (strncmp(arg, "spawn ", 6) == 0) {
    char name[64];
    float x, y, z, heading;
    int n = sscanf(arg + 6, "%63s %f %f %f %f", name, &x, &y, &z, &heading);
    if (n == 1)
      SpawnVehicle(name, false, CVector(0.0f, 0.0f, 0.0f), 0.0f);
    else if (n == 5)
      SpawnVehicle(name, true, CVector(x, y, z), heading);
    else
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh spawn <model> [x y z heading]\n");
  } else if (strncmp(arg, "autopilot ", 10) == 0) {
    AutopilotCommand(arg + 10);
  } else if (strcmp(arg, "autopilot") == 0) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh autopilot <x> <y> [speed] | veh autopilot off\n");
  } else if (strcmp(arg, "repair") == 0) {
    RepairVehicle();
  } else if (strcmp(arg, "exit") == 0) {
    if (!LeaveVehicleNow())
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh exit: the player is not in a vehicle\n");
  } else if (strcmp(arg, "enter") == 0) {
    EnterTestVehicle();
  } else if (strcmp(arg, "delete") == 0) {
    CPed *ped = FindPlayerPed();
    if (ped != nil && ped->bInVehicle && ped->m_pMyVehicle != nil &&
        (s_veh == nil || ped->m_pMyVehicle != s_veh))
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh delete: the player is in %d, which the bridge did "
           "not spawn; "
           "veh exit first if that is the one to remove\n",
           CPools::GetVehiclePool()->GetIndex(ped->m_pMyVehicle));
    if (!DeleteTestVehicle())
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh delete: there is no test vehicle to delete\n");
  } else if (strcmp(arg, "stop") == 0) {
    StopVehicle();
  } else if (strncmp(arg, "speed ", 6) == 0) {
    CVehicle *veh = TargetVehicle();
    if (veh == nil) {
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh speed: no vehicle\n");
      return;
    }
    s_vehSpeed = (float)atof(arg + 6);
    s_vehSpeedHeading = VehicleHeading(veh);
    s_vehSpeedHold = true;
    s_vehDrive = false;
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh speed %.2f held on %d heading %.1f\n", s_vehSpeed,
         CPools::GetVehiclePool()->GetIndex(veh), s_vehSpeedHeading);
  } else if (strncmp(arg, "drive ", 6) == 0) {
    float throttle, steer, brake = 0.0f;
    int n = sscanf(arg + 6, "%f %f %f", &throttle, &steer, &brake);
    if (n >= 2) {
      s_vehThrottle = Clamp(throttle, -1.0f, 1.0f);
      s_vehSteer = Clamp(steer, -1.0f, 1.0f);
      s_vehBrake = Clamp(brake, 0.0f, 1.0f);
      s_vehDrive =
          s_vehThrottle != 0.0f || s_vehSteer != 0.0f || s_vehBrake != 0.0f;
      s_vehSpeedHold = false;
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh drive throttle %.2f steer %.2f brake %.2f%s\n",
           s_vehThrottle, s_vehSteer, s_vehBrake,
           s_vehDrive ? "" : " (released)");
    } else
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: veh drive needs throttle steer [brake]\n");
  } else if (strncmp(arg, "handbrake ", 10) == 0) {
    s_vehHandbrake = strcmp(arg + 10, "on") == 0;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: veh handbrake %s\n",
         s_vehHandbrake ? "on" : "off");
  } else if (strncmp(arg, "invuln ", 7) == 0) {
    s_vehInvuln = strcmp(arg + 7, "on") == 0;
    InvulnVehicle();
  } else if (strcmp(arg, "info") == 0) {
    ReportVehicle();
  } else {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: veh spawn <model> [x y z heading] | veh enter | veh exit "
         "| veh delete | "
         "veh autopilot <x> <y> [speed] | veh autopilot off | "
         "veh repair | veh stop | veh speed <m/s> | veh drive <throttle> "
         "<steer> [brake] | "
         "veh handbrake on|off | veh invuln on|off | veh info\n");
  }
}

// player invuln on|off: the same set of flags SET_PLAYER_INVINCIBLE turns on.
static void PlayerInvuln(bool on) {
  CPed *ped = FindPlayerPed();
  if (ped == nil) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: player invuln: no player\n");
    return;
  }
  ped->bBulletProof = on;
  ped->bFireProof = on;
  ped->bCollisionProof = on;
  ped->bMeleeProof = on;
  ped->bExplosionProof = on;
  if (ped->IsPlayer())
    ((CPlayerPed *)ped)->m_bCanBeDamaged = !on;
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: player invuln %s\n", on ? "on" : "off");
}

// ------------------------------------------------- the player as the view

// How much the stream still owes the picture: the models the renderer asked
// for and has not read yet, plus a channel that is still reading.
static int StreamingBusy(void) {
  int busy = CStreaming::ms_numModelsRequested;
  if (CStreaming::ms_bLoadingBigModel)
    busy++;
  for (int i = 0; i < (int)ARRAY_SIZE(CStreaming::ms_channel); i++)
    if (CStreaming::ms_channel[i].state != CHANNELSTATE_IDLE)
      busy++;
  return busy;
}

// `cam player x y z [yaw] [pitch]`: the view as the player would really see it.
// The camera matrix override of `cam pos` only moves the picture: streaming,
// culling, the LOD tiles and the traffic keep following the player, so the far
// stand-ins stay stand-ins. Moving the player instead and letting the game's
// own camera look is the only way to get the frame a player would get.
static void PlayerViewCommand(const char *arg) {
  float x, y, z, yaw = 0.0f, pitch = 0.0f;
  int n = sscanf(arg, "%f %f %f %f %f", &x, &y, &z, &yaw, &pitch);
  if (n < 3) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: cam player needs x y z [yaw] [pitch]\n");
    return;
  }
  CPed *ped = FindPlayerPed();
  if (ped == nil) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: cam player: no player\n");
    return;
  }
  if (ped->bInVehicle) {
    // a ped inside a car is not the camera's target, and the car's camera
    // is a different one: the player has to be on foot for his view
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: cam player: taking the player out of vehicle %d first\n",
         ped->m_pMyVehicle
             ? CPools::GetVehiclePool()->GetIndex(ped->m_pMyVehicle)
             : -1);
    LeaveVehicleNow();
  }

  // The same teleport `tp` uses, plus a standstill: a player who keeps his
  // speed walks out of the coords the picture is supposed to be from.
  TeleportAndForgetInterp(ped, CVector(x, y, z));
  ped->SetMoveSpeed(0.0f, 0.0f, 0.0f);
  ped->SetTurnSpeed(0.0f, 0.0f, 0.0f);
  if (n >= 4)
    ApplyHeading(ped, yaw);
  // hovering: the new z is the one to hold
  if (s_hoverOn)
    s_hoverZ = z;

  // The view the game has now, so a missing yaw or pitch keeps it instead of
  // jumping to north or level.
  float viewYaw, viewPitch;
  if (s_orbitOn) {
    viewYaw = s_orbitYaw;
    viewPitch = s_orbitPitch;
  } else {
    CVector f = TheCamera.GetMatrix().GetForward();
    f.Normalise();
    viewYaw = RADTODEG(Atan2(f.x, f.y));
    viewPitch = RADTODEG(Asin(Clamp(f.z, -1.0f, 1.0f)));
  }
  if (n >= 4)
    viewYaw = yaw;
  if (n >= 5)
    viewPitch = pitch;

  // The game's own camera, driven through the free cam's Source the way
  // `cam orbit` does, so it stays there frame to frame. The matrix override
  // would be a second, competing pose.
  TakeFreeCam();
  if (!s_orbitOn || s_orbitDist < 2.0f)
    s_orbitDist = 2.0f + TheCamera.m_fPedZoomValueSmooth;
  s_orbitYaw = viewYaw;
  s_orbitPitch = Clamp(viewPitch, -89.0f, 45.0f);
  s_orbitOn = true;
  s_orbitView = true;
  s_camOn = false;
  s_camFovOn = false;
  s_playerView = true;
  AimFreeCamera();

  // The streamed models of the new view arrive over the next frames: the
  // renderer only asks for them once it has drawn from here.
  s_playerViewWait = true;
  s_playerViewStart = CTimer::GetTimeInMilliseconds();
  s_playerViewFrames = 0;
  s_playerViewPeak = 0;
  s_playerViewBusy = s_playerViewStart;
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: cam player %.1f %.1f %.1f yaw %.1f pitch %.1f, waiting for "
       "the "
       "streamed view (free cam %s, mode %d)\n",
       x, y, z, s_orbitYaw, s_orbitPitch, TheCamera.bFreeCam ? "on" : "off",
       (int)TheCamera.Cams[TheCamera.ActiveCam].Mode);
  if (TheCamera.Cams[TheCamera.ActiveCam].Mode != CCam::MODE_FOLLOWPED)
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: cam player drives the follow-ped camera; mode is %d\n",
         (int)TheCamera.Cams[TheCamera.ActiveCam].Mode);
}

// One line when the view has filled in, or when it did not: where the player
// and the camera ended up, the direction the camera really has, and what the
// stream still owed. The models are what a picture depends on, so the count
// stays even when it is zero.
static void ApplyPlayerViewWait(void) {
  if (!s_playerViewWait)
    return;

  s_playerViewFrames++;
  int pending = CStreaming::ms_numModelsRequested;
  if (pending > s_playerViewPeak)
    s_playerViewPeak = pending;
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (StreamingBusy() != 0)
    s_playerViewBusy = now;

  // a quiet frame is only meaningful once the renderer has had a few frames to
  // ask for the new view at all, and a quarter of a second of quiet is what
  // separates "read" from "between two requests"
  bool settled = s_playerViewFrames > 8 && now - s_playerViewBusy >= 250;
  bool timeout = now - s_playerViewStart > 5000;
  if (!settled && !timeout)
    return;
  s_playerViewWait = false;

  CPed *ped = FindPlayerPed();
  CVector playerPos = ped ? ped->GetPosition() : CVector(0.0f, 0.0f, 0.0f);
  CMatrix &m = TheCamera.GetMatrix();
  CVector camPos = m.GetPosition();
  CVector f = m.GetForward();
  f.Normalise();
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: cam player: player %.1f %.1f %.1f camera %.1f %.1f %.1f "
       "yaw %.1f pitch %.1f, %d model%s still missing after %.1f s (peak %d "
       "requested)%s\n",
       playerPos.x, playerPos.y, playerPos.z, camPos.x, camPos.y, camPos.z,
       RADTODEG(Atan2(f.x, f.y)), RADTODEG(Asin(Clamp(f.z, -1.0f, 1.0f))),
       pending, pending == 1 ? "" : "s", (now - s_playerViewStart) / 1000.0f,
       s_playerViewPeak, settled ? "" : ", the stream had not settled");
}

// player hover on|off: hold the player where he is instead of letting gravity
// take him.
static void PlayerHover(bool on) {
  CPed *ped = FindPlayerPed();
  if (on) {
    if (ped == nil) {
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: player hover: no player\n");
      return;
    }
    s_hoverZ = ped->GetPosition().z;
    s_hoverOn = true;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: player hover on, holding %.2f%s\n",
         s_hoverZ,
         ped->bInVehicle
             ? " (he is in a vehicle, hover takes over when he is out)"
             : "");
    return;
  }
  s_hoverOn = false;
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: player hover off, gravity is back\n");
}

// The hold itself, once a frame: the engine re-applies gravity every tick and
// drops the ped the moment nothing is under him, so the z and the vertical
// speed are written back here, the way ApplyVehicleHold does it for a car.
static void ApplyPlayerHover(void) {
  if (!s_hoverOn)
    return;
  CPed *ped = FindPlayerPed();
  if (ped == nil || ped->bInVehicle)
    return;

  CVector pos = ped->GetPosition();
  if (pos.z != s_hoverZ) {
    pos.z = s_hoverZ;
    TeleportAndForgetInterp(ped, pos);
  }
  // zeroing the fall speed is what keeps him up between two of these writes
  CVector speed = ped->GetMoveSpeed();
  ped->SetMoveSpeed(speed.x, speed.y, 0.0f);
  // without ground under him the engine would otherwise blend the fall
  // animation in on the first tick
  ped->bIsStanding = true;
}

static float AngleBetween(const CVector &a, const CVector &b) {
  float d = DotProduct(a, b);
  if (d > 1.0f)
    d = 1.0f;
  if (d < -1.0f)
    d = -1.0f;
  return RADTODEG(Acos(d));
}

// The rotation between two orientations, from the trace of the rotation that
// takes one to the other: the sum of the three dot products. This measures the
// rotation itself, so the angle does not depend on which vector is looked at -
// a vector that is not perpendicular to the rotation axis sweeps a cone, and
// its own angular step is not constant even under a perfect slerp.
static float BasisAngle(const CVector &r1, const CVector &f1, const CVector &u1,
                        const CVector &r2, const CVector &f2,
                        const CVector &u2) {
  float c =
      (DotProduct(r1, r2) + DotProduct(f1, f2) + DotProduct(u1, u2) - 1.0f) *
      0.5f;
  if (c > 1.0f)
    c = 1.0f;
  if (c < -1.0f)
    c = -1.0f;
  return RADTODEG(Acos(c));
}

// The blend that was here before the slerp: lerp the basis vectors, normalise
// them and rebuild the third one, each in its caller's handedness. Kept as the
// reference the slerp is measured against on the same pair of ticks, so the two
// can be compared without a second build.
static void LerpBasis(const CMatrix &prev, const CMatrix &cur, float t,
                      bool camera, CVector &r, CVector &f, CVector &u) {
  f = prev.GetForward() + (cur.GetForward() - prev.GetForward()) * t;
  if (f.MagnitudeSqr() < 1.0e-12f)
    f = cur.GetForward(); // where the old code gave up instead
  f.Normalise();

  if (camera) {
    u = prev.GetUp() + (cur.GetUp() - prev.GetUp()) * t;
    if (u.MagnitudeSqr() < 1.0e-12f)
      u = cur.GetUp();
    u.Normalise();
    // the camera stores its left vector: that is the handedness it had
    r = CrossProduct(u, f);
    r.Normalise();
    u = CrossProduct(f, r);
  } else {
    r = prev.GetRight() + (cur.GetRight() - prev.GetRight()) * t;
    if (r.MagnitudeSqr() < 1.0e-12f)
      r = cur.GetRight();
    r.Normalise();
    u = CrossProduct(r, f);
    u.Normalise();
    r = CrossProduct(f, u);
    r.Normalise();
  }
}

static void PrintSteps(const char *what, const float *steps, int count) {
  static char line[1024];
  int len =
      snprintf(line, sizeof(line), "testbridge:   %-10s rot step deg:", what);
  for (int i = 0; i < count && len > 0 && len + 16 < (int)sizeof(line); i++)
    len += snprintf(line + len, sizeof(line) - len, "%s%.4f", i ? ", " : " ",
                    steps[i]);
  LOGD(LOGCAT_TESTBRIDGE, "%s\n", line);
}

static void PrintStepStats(const char *what, const float *steps, int count) {
  float min = 1.0e9f, max = 0.0f, total = 0.0f;
  for (int i = 0; i < count; i++) {
    total += steps[i];
    if (steps[i] < min)
      min = steps[i];
    if (steps[i] > max)
      max = steps[i];
  }
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge:   %-10s min %.4f max %.4f max/min %.4f total %.3f\n", what,
       min, max, min > 0.0f ? max / min : 0.0f, total);
}

// Samples one tick pair `steps` times with both blends and logs the angular
// step of each. A rotation that is travelled at a constant rate gives equal
// steps; the lerp gives small steps at the ends of the arc and big ones in the
// middle, which is the wobble the slerp is there to remove. The forward vector
// is logged as well, because that is what a frame shows.
// `entity` nil means the camera pair.
static void InterpSamplePair(const char *what, const CEntity *entity,
                             int steps) {
  CMatrix prev, cur;
  bool camera = entity == nil;
  if (!camera) {
    if (!InterpGetTickPair(entity, prev, cur)) {
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: interp steps: the entity has no pair of ticks yet\n");
      return;
    }
  } else if (!InterpGetCameraPair(prev, cur)) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: interp steps: the camera has no pair of ticks yet\n");
    return;
  }

  float span = AngleBetween(prev.GetForward(), cur.GetForward());
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: interp steps %s, %d sub-steps, the tick turns %.3f deg\n",
       what, steps, span);
  if (span < 0.05f) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: interp steps: the pair turns too little to measure; "
         "drive the car around a corner\n");
    return;
  }

  static float slerpRot[64], slerpFwd[64], lerpRot[64], lerpFwd[64];
  int count = 0;
  CVector pSlerpR, pSlerpF, pSlerpU, pLerpR, pLerpF, pLerpU;
  bool have = false;

  for (int i = 0; i <= steps; i++) {
    float t = (float)i / (float)steps;
    CVector r, f, u, lr, lf, lu;

    bool ok = camera ? InterpSampleCameraBasis(t, r, f, u)
                     : InterpSampleBasis(entity, t, r, f, u);
    if (!ok)
      return;
    LerpBasis(prev, cur, t, camera, lr, lf, lu);

    // the camera's first vector is the left one: mirror both bases so the
    // trace below is the rotation and not a reflection
    CVector mr = camera ? -r : r;
    CVector mlr = camera ? -lr : lr;

    if (have && count < (int)ARRAY_SIZE(slerpRot)) {
      slerpRot[count] = BasisAngle(pSlerpR, pSlerpF, pSlerpU, mr, f, u);
      slerpFwd[count] = AngleBetween(pSlerpF, f);
      lerpRot[count] = BasisAngle(pLerpR, pLerpF, pLerpU, mlr, lf, lu);
      lerpFwd[count] = AngleBetween(pLerpF, lf);
      count++;
    }
    pSlerpR = mr, pSlerpF = f, pSlerpU = u;
    pLerpR = mlr, pLerpF = lf, pLerpU = lu;
    have = true;
  }

  PrintSteps("slerp", slerpRot, count);
  PrintSteps("lerp", lerpRot, count);
  PrintStepStats("slerp", slerpRot, count);
  PrintStepStats("lerp", lerpRot, count);
  PrintStepStats("slerp fwd", slerpFwd, count);
  PrintStepStats("lerp fwd", lerpFwd, count);
}

// interp | interp steps [n] | interp cam steps [n]
static void InterpCommand(const char *arg) {
  while (*arg == ' ')
    arg++;

  int entities, slots, slotsMax, bones;
  InterpDebugCounts(&entities, &slots, &slotsMax, &bones);
  InterpPlayerSlots player;
  InterpDebugPlayerSlots(&player);
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: interp bones %d cull %.0f m | blended %d entity "
       "matrices, %d/%d pose slots, %d bones\n",
       (int)Interp::Bones, Interp::Cull, entities, slots, slotsMax, bones);
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge:   player ped in slot %d, %d poses reached the pool "
       "before it in list order; car in slot %d, %d before it\n",
       player.pedSlot, player.pedOrder, player.vehicleSlot,
       player.vehicleOrder);

  if (*arg == '\0')
    return;

  // the two settings the menu rows write, live and not saved
  if (strncmp(arg, "cull", 4) == 0) {
    arg += 4;
    while (*arg == ' ')
      arg++;
    Interp::Cull = (float)atof(arg);
    if (!(Interp::Cull > 0.0f))
      Interp::Cull = 0.0f;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: interp cull %.1f m%s\n", Interp::Cull,
         Interp::Cull > 0.0f ? "" : " (everything is blended)");
    return;
  }
  if (strncmp(arg, "bones", 5) == 0) {
    arg += 5;
    while (*arg == ' ')
      arg++;
    Interp::Bones = strcmp(arg, "off") == 0 ? 0 : 1;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: interp bones %d\n",
         (int)Interp::Bones);
    return;
  }

  bool camera = false;
  if (strncmp(arg, "cam ", 4) == 0 || strcmp(arg, "cam") == 0) {
    camera = true;
    arg += 3;
    while (*arg == ' ')
      arg++;
  }
  if (strncmp(arg, "steps", 5) != 0) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: interp [cull <m>] [bones on|off] [steps [n]] | "
         "interp cam steps [n]\n");
    return;
  }
  arg += 5;

  int steps = 16;
  if (*arg != '\0')
    steps = atoi(arg);
  if (steps < 2)
    steps = 2;
  if (steps > 64)
    steps = 64;

  if (camera) {
    InterpSamplePair("camera", nil, steps);
    return;
  }

  // A ped's entity matrix only moves in the position, its rotation comes from
  // the bones, so the entity measurement is the car's.
  CVehicle *veh = FindPlayerVehicle();
  if (veh == nil)
    veh = TargetVehicle();
  if (veh == nil) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: interp steps: no car; spawn one with veh spawn and "
         "drive it (a ped's turn is blended in its bones), or use interp "
         "cam steps\n");
    return;
  }
  CBaseModelInfo *mi = CModelInfo::GetModelInfo(veh->GetModelIndex());
  InterpSamplePair(mi ? mi->GetModelName() : "vehicle", veh, steps);
}

// ped walk <heading> | ped stop
static void PedCommand(const char *arg) {
  if (strncmp(arg, "walk ", 5) == 0) {
    s_pedWalkHeading = (float)atof(arg + 5);
    s_pedWalk = true;
    CPed *ped = FindPlayerPed();
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: ped walk heading %.1f (camera mode %d orientation %.2f, "
         "inVehicle %d)\n",
         s_pedWalkHeading, (int)TheCamera.Cams[TheCamera.ActiveCam].Mode,
         TheCamera.Orientation, ped && ped->bInVehicle ? 1 : 0);
    if (ped != nil && ped->bInVehicle)
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: ped walk: the player is in a "
                              "vehicle; use veh exit first\n");
  } else if (strcmp(arg, "stop") == 0) {
    s_pedWalk = false;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: ped stop\n");
  } else {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: ped walk <heading> | ped stop\n");
  }
}

// shadow line x0 y0 z0 x1 y1 z1 [samples]
//
// A shadow edge as a number: factors along a straight line on the ground, the
// metres where the factor crosses 0.5, the width of the transition, and a
// five-level profile so the line can be read without the numbers. This is what
// measures "does the edge crawl", "how wide is the penumbra at 5 m and at 30 m"
// and "is there acne on open ground" the same way.
// shadow grid x0 y0 x1 y1 step [z]
//
// A rectangle of ground as one picture: '#' where the sun does not reach, '.' where
// it does, north at the top, with the fraction lit. Finding open ground used to be
// a crawl of single shadow factor requests - hundreds of them, each one a log
// line and a round trip - and a field of shadow is one line this way. The ground
// height comes from the world per column unless z is given, and the samples run at
// the end of the frame the request arrives in, so they read the map this frame's
// camera built rather than the one before the teleport.
static bool s_gridPending;
static int32 s_gridDelay;
static float s_gridX0, s_gridY0, s_gridX1, s_gridY1, s_gridStep, s_gridZ;
static bool s_gridHaveZ;

static void ShadowGridCommand(const char *arg) {
  float x0, y0, x1, y1, step = 2.0f, z = 0.0f;
  int got = sscanf(arg, "%f %f %f %f %f %f", &x0, &y0, &x1, &y1, &step, &z);
  if (got < 5) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow grid needs x0 y0 x1 y1 [step] [z]\n");
    return;
  }
  if (step < 0.2f)
    step = 0.2f;
  int32 cols = (int32)((x1 - x0) / step) + 1;
  int32 rows = (int32)((y1 - y0) / step) + 1;
  if (cols < 2 || rows < 2 || cols * rows > 12000) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: shadow grid %.1f x %.1f m at %.2f m is %d x %d samples; "
         "cap is 12000\n",
         x1 - x0, y1 - y0, step, cols, rows);
    return;
  }
  s_gridX0 = x0;
  s_gridY0 = y0;
  s_gridX1 = x1;
  s_gridY1 = y1;
  s_gridStep = step;
  s_gridZ = z;
  s_gridHaveZ = got >= 6;
  s_gridPending = true;
  // One frame: the map is rebuilt for the pose the caller just set.
  s_gridDelay = 1;
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: shadow grid %.1f %.1f to %.1f %.1f every %.2f m (%d x %d), "
       "reading after the next frame\n",
       x0, y0, x1, y1, step, cols, rows);
}

// Runs after the frame, so the map is the one this frame built.
static void RunPendingGrid(void) {
  if (!s_gridPending)
    return;
  if (s_gridDelay-- > 0)
    return;
  s_gridPending = false;

  int32 cols = (int32)((s_gridX1 - s_gridX0) / s_gridStep) + 1;
  int32 rows = (int32)((s_gridY1 - s_gridY0) / s_gridStep) + 1;
  static CVector points[12000];
  static float factors[12000];
  // The ground the samples sat on, so water and roofs can be told from a street:
  // a grid over the sea is all lit and means nothing.
  float zlo = 1.0e9f, zhi = -1.0e9f;
  for (int32 r = 0; r < rows; r++) {
    // North at the top: the last row is the far one.
    float y = s_gridY1 - (float)r * s_gridStep;
    for (int32 c = 0; c < cols; c++) {
      float x = s_gridX0 + (float)c * s_gridStep;
      float z = s_gridHaveZ ? s_gridZ : CWorld::FindGroundZForCoord(x, y);
      points[r * cols + c] = CVector(x, y, z);
      if (z < zlo)
        zlo = z;
      if (z > zhi)
        zhi = z;
    }
  }
  if (!CoralShadow::FactorsAt(points, cols * rows, factors)) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow grid: no map for this frame\n");
    return;
  }

  static char block[12000 + 256];
  int32 at = 0;
  int32 lit = 0;
  int32 other = 0;
  int32 worst = 0;
  for (int32 r = 0; r < rows; r++) {
    if (at > (int32)sizeof(block) - (cols + 2)) {
      worst = r;
      break;
    }
    for (int32 c = 0; c < cols; c++) {
      // A point whose ground is not the level the caller asked about is marked
      // rather than counted: a grid over the sea is all lit and means nothing,
      // and so is one over a roof.
      bool elsewhere = s_gridHaveZ &&
                       Abs(points[r * cols + c].z - s_gridZ) > 1.0f;
      if (elsewhere) {
        other++;
        block[at++] = '~';
        continue;
      }
      bool shadowed = factors[r * cols + c] < 0.999f;
      if (!shadowed)
        lit++;
      block[at++] = shadowed ? '#' : '.';
    }
    block[at++] = '\n';
  }
  block[at] = '\0';
  int32 total = cols * rows;
  int32 checked = total - other;
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: shadow grid %.0f %.0f to %.0f %.0f, %.2f m, %d x %d = %d "
       "samples, lit %.1f%% of %d at this level (%d elsewhere), ground z "
       "%.1f..%.1f, maps %s (darker) %s\n%s",
       s_gridX0, s_gridY0, s_gridX1, s_gridY1, s_gridStep, cols, rows, total,
       checked > 0 ? 100.0f * (float)lit / (float)checked : 0.0f, checked,
       other, zlo, zhi, CoralShadow::NearEnabled() ? "near+far" : "far",
       worst ? " (block truncated)" : "", block);
}

static void ShadowLineCommand(const char *arg) {
  float x0, y0, z0, x1, y1, z1;
  int32 n = 64;
  int got = sscanf(arg, "%f %f %f %f %f %f %d", &x0, &y0, &z0, &x1, &y1, &z1, &n);
  if (got < 6) {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow line needs x0 y0 z0 x1 y1 z1 [n]\n");
    return;
  }
  if (n < 2)
    n = 2;
  if (n > 256)
    n = 256;

  static float factors[256];
  if (!CoralShadow::LineFactors(CVector(x0, y0, z0), CVector(x1, y1, z1), n,
                                factors)) {
    LOGD(LOGCAT_TESTBRIDGE, "shadow line: no map for this frame\n");
    return;
  }

  float span = (CVector(x1, y1, z1) - CVector(x0, y0, z0)).Magnitude();
  float step = span / (float)(n - 1);
  float lo = 1.0f, hi = 1.0f;
  for (int32 i = 0; i < n; i++) {
    if (factors[i] < lo)
      lo = factors[i];
    if (factors[i] > hi)
      hi = factors[i];
  }

  // The crossings of 0.5, interpolated between the two samples that straddle
  // it: a grid of 10 cm gives the edge to a centimetre.
  int32 crossings = 0;
  float at[8];
  for (int32 i = 1; i < n && crossings < 8; i++) {
    float a = factors[i - 1], b = factors[i];
    if ((a - 0.5f) * (b - 0.5f) < 0.0f) {
      float t = (0.5f - a) / (b - a);
      at[crossings++] = (float)(i - 1 + t) * step;
    }
  }

  char profile[258];
  static const char ramp[] = "##+:. "; // 1 lit .. 0 shadowed
  for (int32 i = 0; i < n; i++) {
    int32 level = (int32)(factors[i] * 4.99f); // 0..4, 4 is fully lit
    if (level < 0)
      level = 0;
    if (level > 4)
      level = 4;
    profile[i] = ramp[4 - level];
  }
  profile[n] = '\0';

  // Each run of samples whose factor is strictly between 0.05 and 0.95 is one
  // transition, and its width in metres is the penumbra on that edge. "How wide
  // is the edge at 5 m and at 30 m" is this number; the distance between the
  // first and last 0.5 crossing is the width of the whole shadow instead, which
  // is not the same question.
  char soft[160] = "";
  int softLen = 0;
  float widest = 0.0f;
  for (int32 i = 0; i < n;) {
    if (factors[i] > 0.05f && factors[i] < 0.95f) {
      int32 start = i;
      float crossingAt = -1.0f;
      while (i < n && factors[i] > 0.05f && factors[i] < 0.95f) {
        if (crossingAt < 0.0f && i > 0 &&
            (factors[i - 1] - 0.5f) * (factors[i] - 0.5f) < 0.0f)
          crossingAt = ((float)(i - 1) +
                        (0.5f - factors[i - 1]) / (factors[i] - factors[i - 1])) *
                       step;
        i++;
      }
      float width = (float)(i - start) * step;
      float mid = crossingAt >= 0.0f
                      ? crossingAt
                      : ((float)start + (float)(i - start) * 0.5f) * step;
      if (width > widest)
        widest = width;
      if (softLen < (int32)sizeof(soft) - 16)
        softLen += snprintf(soft + softLen, sizeof(soft) - softLen, "%s%.2f@%.2f",
                            softLen ? " " : "", width, mid);
    } else {
      i++;
    }
  }

  char edge[128] = "";
  int len = 0;
  for (int32 i = 0; i < crossings && len < (int32)sizeof(edge) - 16; i++)
    len += snprintf(edge + len, sizeof(edge) - len, "%s%.2f", i ? ", " : "", at[i]);

  LOGD(LOGCAT_TESTBRIDGE,
       "shadow line %.1f %.1f %.1f -> %.1f %.1f %.1f, %d samples over %.2f m "
       "(step %.3f m) | min %.2f max %.2f | 0.5 at %s m | penumbra %s (widest "
       "%.2f m) | %s\n",
       x0, y0, z0, x1, y1, z1, n, span, step, lo, hi, crossings ? edge : "none",
       softLen ? soft : "none", widest, profile);
}

static void RunCommand(char *line) {
  // trim
  while (*line == ' ' || *line == '\t')
    line++;
  size_t len = strlen(line);
  while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' ||
                     line[len - 1] == ' '))
    line[--len] = '\0';
  if (len == 0 || line[0] == '#')
    return;

  LOGD(LOGCAT_TESTBRIDGE, "testbridge: %s\n", line);

  if (strcmp(line, "state") == 0) {
    WriteState();
  } else if (strcmp(line, "trace") == 0) {
    CScriptThreads::Trace();
  } else if (strncmp(line, "shot", 4) == 0) {
    if (strncmp(line, "shot burst ", 11) == 0) {
      // N consecutive rendered frames, from inside the frame loop. A shot a
      // second samples the same in-flight slot every time and cannot see an
      // alternation of two frames.
      int n = atoi(line + 11);
      if (n > 0 && n <= 600) {
        s_burstRemaining = n;
        s_burstIndex = 0;
        s_shotName[0] = '\0';
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: burst of %d frames\n", n);
      } else {
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: shot burst needs 1..600\n");
      }
    } else {
      strncpy(s_shotName, "opencode-shot.png", sizeof(s_shotName) - 1);
      s_shotName[sizeof(s_shotName) - 1] = '\0';
    }
  } else if (strncmp(line, "reload ", 7) == 0) {
    const char *what = line + 7;
    if (strcmp(what, "level") == 0) {
      CModLoader::Reload();
      if (CPools::GetPtrNodePool())
        CModLoader::RequestLevelReload();
    } else if (strcmp(what, "mods") == 0) {
      CModLoader::Reload();
    } else if (strcmp(what, "materials") == 0) {
      // The material tables' tuning loop: edit materials/<txd>.toml, write
      // "reload materials" here, and the next frame draws with it.
      int entries = CoralMaterials::Reload();
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: materials reloaded, %d entries, %d textures\n", entries,
           CoralMaterials::TextureCount());
    } else if (strcmp(what, "restart") == 0) {
      CModLoader::Reload();
      if (CPools::GetPtrNodePool()) {
        FrontEndMenuManager.m_bMenuActive = false;
        CTimer::EndUserPause();
        FrontEndMenuManager.m_bWantToRestart = true;
        if (gGameState == GS_PLAYING_GAME)
          FrontEndMenuManager.m_bWantToLoad = true;
      }
    }
  } else if (strncmp(line, "mod ", 4) == 0) {
    // the name can hold spaces ("artemowsk city"), so the state is the last
    // word and everything before it is the name, quoted or not
    char *arg = line + 4;
    char *state = strrchr(arg, ' ');
    if (state != nil) {
      *state++ = '\0';
      size_t len = strlen(arg);
      if (len > 1 && arg[0] == '"' && arg[len - 1] == '"') {
        arg[len - 1] = '\0';
        arg++;
      }
      int index = FindMod(arg);
      if (index < 0) {
        // allow the index too
        index = atoi(arg);
        if (index < 0 || index >= CModLoader::GetModCount())
          index = -1;
      }
      if (index >= 0) {
        CModLoader::SetModEnabled(index, strcmp(state, "on") == 0);
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: mod %s -> %s\n",
             CModLoader::GetModName(index), state);
      } else
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: no mod called %s\n", arg);
    }
  } else if (strncmp(line, "tp ", 3) == 0) {
    float x, y, z, h;
    int n = sscanf(line + 3, "%f %f %f %f", &x, &y, &z, &h);
    if (n >= 3) {
      CPed *ped = FindPlayerPed();
      if (ped) {
        TeleportAndForgetInterp(ped, CVector(x, y, z));
        if (n == 4)
          ped->SetHeading(h);
        // The hover holds a height, and the height it holds has to be the
        // new one: a hover that pins the ground height the player was
        // standing at before the teleport drops him the moment the frame
        // after it runs.
        if (s_hoverOn)
          s_hoverZ = z;
        CVector at = ped->GetPosition();
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: tp state %d attached %d inVehicle %d -> %.1f %.1f "
             "%.1f\n",
             (int)ped->GetPedState(), ped->m_attachedTo != nil ? 1 : 0,
             ped->bInVehicle ? 1 : 0, at.x, at.y, at.z);
      }
    }
  } else if (strncmp(line, "map", 3) == 0) {
    MapCommand(line[3] == '\0' ? "" : line + 4);
  } else if (strncmp(line, "gps", 3) == 0) {
    GpsCommand(line[3] == '\0' ? "" : line + 4);
  } else if (strncmp(line, "menu", 4) == 0) {
    if (line[4] == '\0') {
      MenuDump();
    } else if (strcmp(line + 5, "open") == 0) {
      // The path the game itself takes when the pad asks for the menu:
      // CMenuManager::Process fades in, loads the frontend textures and
      // pauses the game. Forcing m_bMenuActive skipped all of it and drew
      // a black screen with the rows on top.
      FrontEndMenuManager.RequestFrontEndStartUp();
      MenuDump();
    } else if (strcmp(line + 5, "close") == 0) {
      FrontEndMenuManager.RequestFrontEndShutDown();
      MenuDump();
    } else if (strncmp(line + 5, "select ", 7) == 0) {
      int option = atoi(line + 12);
      if (option >= 0 && option < NUM_MENUROWS)
        FrontEndMenuManager.m_nCurrOption = option;
      MenuDump();
    } else if (strncmp(line + 5, "page ", 5) == 0) {
      int page = atoi(line + 10);
      if (page >= 0 && page < MENUPAGES) {
        FrontEndMenuManager.m_nCurrScreen = page;
        FrontEndMenuManager.m_nCurrOption = 0;
#ifdef CUSTOM_FRONTEND_OPTIONS
        // Jumping straight to a page skips the switch that lays it out
        if (page == MENUPAGE_STORY_SELECT)
          StoryMenuRefresh();
        else if (page == MENUPAGE_LOAD_STORY_SELECT)
          LoadStoryMenuRefresh();
        else if (page == MENUPAGE_CHOOSE_LOAD_SLOT ||
                 page == MENUPAGE_CHOOSE_SAVE_SLOT ||
                 page == MENUPAGE_CHOOSE_DELETE_SLOT)
          SlotMenuRefresh();
        else if (page == MENUPAGE_NEW_GAME)
          NewGameMenuRefresh();
        else if (page == MENUPAGE_MODS)
          ModsMenuRefresh();
        else if (page == MENUPAGE_LANGUAGE_SETTINGS)
          LanguageMenuRefresh();
#endif
      }
      MenuDump();
    } else if (strncmp(line + 5, "key ", 4) == 0) {
      MenuKey(line + 9);
    } else {
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: menu | menu open | menu close | menu select <n> | menu "
           "page <n> | menu key down|up|left|right|select|back|start\n");
    }
  } else if (strncmp(line, "car ", 4) == 0) {
    char name[64];
    if (sscanf(line + 4, "%63s", name) == 1)
      SpawnVehicle(name, false, CVector(0.0f, 0.0f, 0.0f), 0.0f);
  } else if (strncmp(line, "veh ", 4) == 0) {
    VehicleCommand(line + 4);
  } else if (strncmp(line, "cam ", 4) == 0) {
    CameraCommand(line + 4);
  } else if (strcmp(line, "cam") == 0) {
    CameraCommand("help");
  } else if (strncmp(line, "player invuln ", 14) == 0) {
    PlayerInvuln(strcmp(line + 14, "on") == 0);
  } else if (strncmp(line, "player hover ", 13) == 0) {
    PlayerHover(strcmp(line + 13, "on") == 0);
  } else if (strcmp(line, "player") == 0) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: player invuln on|off | player hover on|off\n");
  } else if (strncmp(line, "ped ", 4) == 0) {
    PedCommand(line + 4);
  } else if (strncmp(line, "area ", 5) == 0) {
    // The interior the game thinks it is in. The script normally sets it on
    // a door; this is the same state without walking through one, so an
    // interior frame can be tested directly.
    CGame::currArea = atoi(line + 5);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: area %d%s\n", CGame::currArea,
         CGame::IsInInterior() ? " (interior)" : " (outside)");
  } else if (strncmp(line, "time ", 5) == 0) {
    int h, m;
    if (sscanf(line + 5, "%d %d", &h, &m) == 2)
      CClock::SetGameClock((uint8)h, (uint8)m);
  } else if (strncmp(line, "weather", 7) == 0) {
    // The row the sky is drawn from. A comparison frame is only the same frame
    // if the weather matches, and the row drifts between runs on its own, so a
    // gate pins it here and the state line reports what it actually got.
    const char *arg = line[7] == '\0' ? "" : line + 8;
    if (*arg == '\0') {
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: weather row %d -> %d (forced %d, interp %.2f, clouds "
           "%.2f, extra sunny %.2f)\n",
           (int)CWeather::OldWeatherType, (int)CWeather::NewWeatherType,
           (int)CWeather::ForcedWeatherType, CWeather::InterpolationValue,
           CWeather::CloudCoverage, CWeather::ExtraSunnyness);
    } else if (strcmp(arg, "random") == 0) {
      CWeather::ForceWeather(WEATHER_RANDOM);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: weather released (forced %d)\n",
           (int)CWeather::ForcedWeatherType);
    } else {
      int row = atoi(arg);
      if (row >= 0 && row < WEATHER_TOTAL) {
        CWeather::ForceWeatherNow((int16)row);
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: weather forced to row %d\n", row);
      } else
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: weather row 0..%d\n",
             WEATHER_TOTAL - 1);
    }
  } else if (strncmp(line, "matfx", 5) == 0) {
    // The environment map's switches, for the pair a comparison run takes
    // without moving the camera: with the light applied the reflection carries
    // the lit colour and falls in the shade, without it the reflection is the
    // effect's own constant.
    const char *arg = line[5] == '\0' ? "" : line + 6;
    if (strncmp(arg, "applylight ", 11) == 0) {
      rw::MatFX::envMapApplyLight = strcmp(arg + 11, "on") == 0;
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: matfx apply light %d\n",
           rw::MatFX::envMapApplyLight ? 1 : 0);
    } else if (strncmp(arg, "flipu ", 6) == 0) {
      rw::MatFX::envMapFlipU = strcmp(arg + 6, "on") == 0;
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: matfx flip u %d\n",
           rw::MatFX::envMapFlipU ? 1 : 0);
    } else {
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: matfx applylight on|off | matfx flipu on|off (apply "
           "light %d, flip u %d)\n",
           rw::MatFX::envMapApplyLight ? 1 : 0, rw::MatFX::envMapFlipU ? 1 : 0);
    }
  } else if (strncmp(line, "shadow depth image ", 19) == 0) {
    // The image the shader samples, as a file: the probe's map is the colour
    // copy, and when their numbers disagree only the picture says which one the
    // frame is built from.
    const char *arg = line + 19;
    while (*arg == ' ')
      arg++;
    if (CoralShadow::RequestDepthImage(arg))
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow depth image %s requested\n",
           arg);
    else
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: shadow depth image: no map for this frame\n");
  } else if (strncmp(line, "shadow depth", 12) == 0) {
    // The device's own depth attachment, four texels of it. The probes read the
    // colour image, which the CPU can lock; this is the resource the shader
    // samples, and a lit surface where a shadow belongs is a question about this
    // image and no other.
    CoralShadow::RequestDepthReadback();
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow depth readback requested\n");
  } else if (strncmp(line, "shadow skip", 11) == 0) {
    // An exclusion A/B in one launch: the scene differs between launches, so two
    // shots from one run are the only comparable pair.
    const char *arg = line[11] == '\0' ? "" : line + 12;
    CoralShadow::SetSkipList(arg);
  } else if (strncmp(line, "shadow image ", 13) == 0) {
    // The map itself, as a file. "There is no shadow on screen" is either a map
    // with nothing in it, a map full of something it should not have, or a map
    // the shaded pass is not reading - and the picture of the map says which in
    // one look, where a summary line has not.
    const char *arg = line + 13;
    while (*arg == ' ')
      arg++;
    bool nearMap = false;
    if (strncmp(arg, "near ", 5) == 0) {
      nearMap = true;
      arg += 5;
      while (*arg == ' ')
        arg++;
    }
    if (CoralShadow::WriteMapImage(arg, nearMap))
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow image %s written (%s map)\n",
           arg, nearMap ? "near" : "far");
    else
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: shadow image: no %s map for this frame\n",
           nearMap ? "near" : "far");
  } else if (strncmp(line, "shadow", 6) == 0) {
    // Runtime switch for the sun map, so one run can take the same frame with
    // it off and on: the world does not change between two launches, and a
    // diff of the pair is a shadow shape or it is nothing.
    const char *arg = line[6] == '\0' ? "" : line + 7;
    if (strcmp(arg, "on") == 0) {
      CoralShadow::SetEnabled(true);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow on\n");
    } else if (strcmp(arg, "off") == 0) {
      CoralShadow::SetEnabled(false);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow off\n");
    } else if (strncmp(arg, "skip ", 5) == 0) {
      CoralShadow::SetSkipName(arg + 5);
    } else if (strncmp(arg, "probe", 5) == 0) {
      // "shadow probe" on its own is a question. The test here used to be
      // `strcmp(arg + 5, " 0") != 0`, so anything but the exact text " 0" -
      // a bare query, a second space - switched the probe on, and the run then
      // logged a line per vehicle per frame while the harness believed it had
      // asked for nothing.
      const char *state = arg + 5;
      while (*state == ' ')
        state++;
      if (*state != '\0') {
        bool on = strcmp(state, "1") == 0 || strcmp(state, "on") == 0 ||
                  strcmp(state, "true") == 0;
        bool off = strcmp(state, "0") == 0 || strcmp(state, "off") == 0 ||
                   strcmp(state, "false") == 0;
        if (on || off)
          CoralShadow::SetProbe(on);
        else
          LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow probe needs 0|1\n");
      }
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow probe %d\n",
           CoralShadow::ProbeEnabled() ? 1 : 0);
    } else if (strncmp(arg, "nearfactor", 10) == 0) {
      // The near map's answer alone, so a missing car shadow says whether the
      // map is empty or the sample is off. Before the "near" switch below, which
      // would otherwise take the same prefix.
      float x, y, z;
      if (sscanf(arg + 10, "%f %f %f", &x, &y, &z) == 3) {
        CVector up(0.0f, 0.0f, 1.0f);
        float factor = 1.0f, stored = -1.0f;
        if (CoralShadow::NearFactorAt(CVector(x, y, z), up, &factor, &stored))
          LOGD(LOGCAT_TESTBRIDGE,
               "shadow nearfactor %.2f at %.1f %.1f %.1f (stored %.1f m)\n",
               factor, x, y, z, stored);
        else
          LOGD(LOGCAT_TESTBRIDGE, "shadow nearfactor: no near map this frame\n");
      }
    } else if (strncmp(arg, "near", 4) == 0) {
      // The near map, off unless a run asks for it: on and off are the same frame
      // with and without the pass that draws the moving casters, so the fps
      // difference is that pass. Turning it *off* while the game runs still kills
      // the process (see the state declaration in CoralShadow.cpp); ask for it on
      // at the start of a run.
      const char *state = arg + 4;
      while (*state == ' ')
        state++;
      CoralShadow::SetNearEnabled(strcmp(state, "off") != 0 &&
                                   strcmp(state, "0") != 0);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow near %d\n",
           CoralShadow::NearEnabled() ? 1 : 0);
    } else if (strncmp(arg, "grid", 4) == 0) {
      ShadowGridCommand(arg + 4);
    } else if (strncmp(arg, "line", 4) == 0) {
      ShadowLineCommand(arg + 4);
    } else if (strncmp(arg, "view", 4) == 0) {
      // The pipeline's debug channel, for the factor-as-picture check.
      Coral::DebugView = atoi(arg + 4);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral debug view %d\n",
           (int32)Coral::DebugView);
    } else if (strncmp(arg, "factor", 6) == 0) {
      // The factor a receiver at a world point gets from this frame's map, so a
      // shadowed spot is found by arithmetic instead of by guessing coordinates.
      float x, y, z;
      if (sscanf(arg + 6, "%f %f %f", &x, &y, &z) == 3) {
        CVector point(x, y, z);
        CVector up(0.0f, 0.0f, 1.0f);
        float factor = 1.0f, stored = -1.0f, own = -1.0f;
        if (CoralShadow::FactorAt(point, up, &factor, &stored, &own))
          LOGD(LOGCAT_TESTBRIDGE,
               "shadow factor %.2f at %.1f %.1f %.1f (stored %.1f m vs own "
               "%.1f m)\n",
               factor, x, y, z, stored, own);
        else
          LOGD(LOGCAT_TESTBRIDGE, "shadow factor: no map for this frame\n");
      }
    } else if (strncmp(arg, "cross", 5) == 0) {
      // The two-map cross: both matrices on one point, both images at both of
      // the coordinates they give. A convention bug shows as a uv that reads
      // far away while its mirror reads the receiver; a crossed pair shows as
      // a near coordinate finding the receiver in one image and a far one in
      // the other. Four numbers, two matrices, two images.
      float x, y, z;
      if (sscanf(arg + 5, "%f %f %f", &x, &y, &z) == 3) {
        CVector up(0.0f, 0.0f, 1.0f);
        if (CoralShadow::CrossAt(CVector(x, y, z), up))
          LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow cross at %.1f %.1f %.1f\n",
               x, y, z);
        else
          LOGD(LOGCAT_TESTBRIDGE, "shadow cross: no map for this frame\n");
      } else {
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: shadow cross needs x y z\n");
      }
    } else {
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: shadow on|off | shadow near on|off | shadow probe 0|1 | "
           "shadow view <n> | shadow factor <x> <y> <z> | shadow cross <x> <y> "
           "<z> | shadow line x0 y0 z0 x1 y1 z1 [n]\n");
    }
  } else if (strncmp(line, "shadow factor ", 14) == 0) {
    // The factor a receiver at a world point gets from this frame's map, so a
    // shadowed spot is found by arithmetic instead of by guessing coordinates.
    float x, y, z;
    if (sscanf(line + 14, "%f %f %f", &x, &y, &z) == 3) {
      CVector point(x, y, z);
      CVector up(0.0f, 0.0f, 1.0f);
      float factor = 1.0f, stored = -1.0f, own = -1.0f;
      if (CoralShadow::FactorAt(point, up, &factor, &stored, &own))
        LOGD(LOGCAT_TESTBRIDGE,
             "shadow factor %.2f at %.1f %.1f %.1f (stored %.1f m vs own %.1f m)\n",
             factor, x, y, z, stored, own);
      else
        LOGD(LOGCAT_TESTBRIDGE, "shadow factor: no map for this frame\n");
    }
  } else if (strncmp(line, "coral alpha", 11) == 0) {
    // The colour pass's alpha test, live: a leaf card's cut-out on and off in
    // the same frame's terms, which is the only pair that isolates the test.
#ifdef RW_VULKAN
    const char *arg = line + 11;
    while (*arg == ' ')
      arg++;
    if (strncmp(arg, "mips ", 5) == 0) {
      const char *state = arg + 5;
      bool on = strcmp(state, "on") == 0 || strcmp(state, "1") == 0;
      bool off = strcmp(state, "off") == 0 || strcmp(state, "0") == 0;
      if (on || off) {
        rw::vulkan::objSetAlphaMips(on);
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral alpha mips %d\n", on ? 1 : 0);
      } else
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral alpha mips %d (on|off)\n",
             rw::vulkan::objAlphaMipsEnabled() ? 1 : 0);
      return;
    }
    bool on = strcmp(arg, "on") == 0 || strcmp(arg, "1") == 0;
    bool off = strcmp(arg, "off") == 0 || strcmp(arg, "0") == 0;
    if (on || off) {
      rw::vulkan::objSetAlphaCut(on);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral alpha cut %d\n", on ? 1 : 0);
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral alpha cut %d (on|off)\n",
           rw::vulkan::objAlphaCutEnabled() ? 1 : 0);
#else
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: this backend has no alpha cut switch\n");
#endif
  } else if (strncmp(line, "coral bloom ", 12) == 0) {
    // The bloom dial, live: the pair that answers "does a highlight bleed into
    // its neighbours" is one frame with it on and the same frame with it off.
#ifdef EXTENDED_PIPELINES
    CoralHDR::Bloom = (float)atof(line + 12);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral bloom %.2f\n", CoralHDR::Bloom);
#endif
  } else if (strncmp(line, "coral exposure ", 15) == 0) {
#ifdef EXTENDED_PIPELINES
    CoralHDR::Exposure = (float)atof(line + 15);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral exposure %.2f\n",
         CoralHDR::Exposure);
#endif
  } else if (strncmp(line, "title ", 6) == 0) {
    // A script's own name for this window, on top of the install's name.
    SetWindowTitle(line + 6);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: window title -> %s\n", line + 6);
  } else if (strncmp(line, "hdrprobe ", 9) == 0) {
    // The HDR target read back once a second: is anything in this frame above
    // 1.0, and what does the emitter's own pixel hold.
#ifdef EXTENDED_PIPELINES
    CoralHDR::SetProbe(strcmp(line + 9, "on") == 0);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: hdr probe %s\n",
         CoralHDR::ProbeOn() ? "on" : "off");
#endif
  } else if (strncmp(line, "hdrpixel ", 9) == 0) {
#ifdef EXTENDED_PIPELINES
    int x, y;
    if (sscanf(line + 9, "%d %d", &x, &y) == 2) {
      CoralHDR::SetProbePixel(x, y);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: hdr probe pixel %d %d\n", x, y);
    }
#endif
  } else if (strncmp(line, "hdr ", 4) == 0) {
    // HDR on or off in one process, so the same frame can be measured twice.
    CoralHDR::SetEnabled(strcmp(line + 4, "on") == 0);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: hdr %s\n",
         CoralHDR::Enabled() ? "on" : "off");
  } else if (strncmp(line, "ao", 2) == 0) {
    // The occlusion switches, for the pair a run has to take without moving the
    // camera: off allocates nothing at all, so the difference between the two
    // pictures is the effect and the frame rate of running it.
    const char *arg = line[2] == '\0' ? "" : line + 3;
    if (strcmp(arg, "on") == 0) {
      // A number, not a code path. The occlusion is computed in the shaded
      // program from the frame's depth snapshot, which is taken every frame
      // whether this is on or off: the setting moves one float and nothing else
      // is enabled, allocated, destroyed or rebound. SetEnabled used to destroy
      // the pass's resources on the way out, and a frame taken across that was
      // measured 0.46 levels apart from one that never walked the path at all.
      CoralAO::AO = 1;
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: ao on, strength %.2f\n",
           CoralAO::AOStrength);
    } else if (strcmp(arg, "off") == 0) {
      CoralAO::AO = 0;
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: ao off\n");
    } else if (strncmp(arg, "debug", 5) == 0) {
      CoralAO::AODebug = arg[5] == '\0' ? 1 : (int8_t)atoi(arg + 6);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: ao debug %d\n",
           (int32)CoralAO::AODebug);
    } else if (strcmp(arg, "probe") == 0) {
      CoralAO::ProbeBuffers();
    } else if (strncmp(arg, "diagnose", 8) == 0) {
      CoralAO::DiagnosePass(strcmp(arg + 9, "on") == 0);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: ao diagnose %s\n", arg + 9);
    } else if (strcmp(arg, "info") == 0) {
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: ao %d sky strength %.2f ready %d\n", CoralAO::AO != 0,
           CoralAO::OcclusionStrength(), CoralAO::Ready() ? 1 : 0);
    } else {
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: ao on|off | ao debug 0-4 | ao info | ao probe\n");
    }
  } else if (strncmp(line, "coralzerolights ", 16) == 0) {
    // The light-ownership test: zero the engine's ambient and directional
    // colours for every frame, so an A/B taken here differs only by what the
    // engine still drives. Runtime, so both halves are the same frame state.
#ifdef EXTENDED_PIPELINES
    Coral::DebugZeroLights = strcmp(line + 16, "on") == 0;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral zeroed lights %s\n",
         Coral::DebugZeroLights ? "on" : "off");
#endif
  } else if (strncmp(line, "coral normalmaps ", 17) == 0) {
    // The material tables' master switch, for the before/after pair: one run,
    // one camera, the frame changes by the normal maps and nothing else.
#ifdef EXTENDED_PIPELINES
    Coral::NormalMaps = strcmp(line + 17, "on") == 0;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral normal maps %s\n",
         Coral::NormalMaps ? "on" : "off");
#endif
  } else if (strncmp(line, "coral normalstrength ", 21) == 0) {
#ifdef EXTENDED_PIPELINES
    Coral::NormalStrength = (float)atof(line + 21);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral normal strength %.2f\n",
         Coral::NormalStrength);
#endif
  } else if (strncmp(line, "uvband ", 7) == 0) {
    // Where the top of a model sits in its texture: a mask for an emissive head
    // has to be drawn in the texture's own UV space, and a model with one
    // material for the whole post gives no other way to find the lens.
    // Arguments: x y z radius band - the world point, how far to look, and how
    // many metres down from the model's top count as "head".
#ifdef EXTENDED_PIPELINES
    float x, y, z, r, band;
    if (sscanf(line + 7, "%f %f %f %f %f", &x, &y, &z, &r, &band) == 5) {
      CVector eye(x, y, z);
      int32 x0 = CWorld::GetSectorIndexX(eye.x - r);
      int32 x1 = CWorld::GetSectorIndexX(eye.x + r);
      int32 y0 = CWorld::GetSectorIndexY(eye.y - r);
      int32 y1 = CWorld::GetSectorIndexY(eye.y + r);
      for (int32 sy = y0; sy <= y1; sy++) {
        for (int32 sx = x0; sx <= x1; sx++) {
          CSector *sector = CWorld::FindSector(sx, sy);
          if (sector == nil)
            continue;
          for (int32 list = 0; list < NUMSECTORENTITYLISTS; list += 2) {
            for (CPtrNode *node = sector->m_lists[list].first; node != nil;
                 node = node->next) {
              CEntity *e = (CEntity *)node->item;
              if (e == nil || e->m_rwObject == nil)
                continue;
              CVector d = e->GetPosition() - eye;
              if (d.MagnitudeSqr() > r * r)
                continue;
              CBaseModelInfo *mi = CModelInfo::GetModelInfo(e->GetModelIndex());
              if (RwObjectGetType(e->m_rwObject) != rpATOMIC)
                continue;
              RpAtomic *atomic = e->GetAtomic();
              rw::Geometry *g = atomic ? atomic->geometry : nil;
              if (g == nil || g->numVertices == 0 || g->numTexCoordSets == 0 ||
                  g->texCoords[0] == nil || g->morphTargets == nil)
                continue;
              const rw::Matrix *m = atomic->getFrame()->getLTM();
              rw::V3d *verts = g->morphTargets[0].vertices;
              float top = -1e30f, bottom = 1e30f;
              for (int32 v = 0; v < g->numVertices; v++) {
                rw::V3d w;
                rw::V3d::transformPoints(&w, &verts[v], 1, m);
                if (w.z > top)
                  top = w.z;
                if (w.z < bottom)
                  bottom = w.z;
              }
              float umin = 1e30f, umax = -1e30f, vmin = 1e30f, vmax = -1e30f;
              float bumin = 1e30f, bumax = -1e30f, bvmin = 1e30f, bvmax = -1e30f;
              int32 taken = 0, below = 0;
              for (int32 v = 0; v < g->numVertices; v++) {
                rw::V3d w;
                rw::V3d::transformPoints(&w, &verts[v], 1, m);
                rw::TexCoords t = g->texCoords[0][v];
                if (w.z < top - band) {
                  // The pole: if these uvs sit inside the head's, no mask can
                  // separate them and the model needs a second material.
                  if (t.u < bumin) bumin = t.u;
                  if (t.u > bumax) bumax = t.u;
                  if (t.v < bvmin) bvmin = t.v;
                  if (t.v > bvmax) bvmax = t.v;
                  below++;
                  continue;
                }
                if (t.u < umin) umin = t.u;
                if (t.u > umax) umax = t.u;
                if (t.v < vmin) vmin = t.v;
                if (t.v > vmax) vmax = t.v;
                taken++;
              }
              LOGD(LOGCAT_TESTBRIDGE,
                   "uvband: %s -> %s world z %.1f..%.1f, head %.1f m: %d verts, u "
                   "%.3f..%.3f v %.3f..%.3f | pole %d verts, u %.3f..%.3f v "
                   "%.3f..%.3f\n",
                   mi ? mi->GetModelName() : "?",
                   g->matList.numMaterials > 0 && g->matList.materials[0] &&
                           g->matList.materials[0]->texture
                       ? g->matList.materials[0]->texture->name
                       : "none",
                   bottom, top, band, taken, umin, umax, vmin, vmax, below,
                   bumin, bumax, bvmin, bvmax);
            }
          }
        }
      }
    }
#endif
  } else if (strncmp(line, "coral lightprobe ", 17) == 0) {
    // What the frame's light list has at a world point, and what it does to it.
    // The shader's own arithmetic, so a point that should be under a lamp can be
    // read instead of photographed.
#ifdef EXTENDED_PIPELINES
    float x, y, z;
    if (sscanf(line + 17, "%f %f %f", &x, &y, &z) == 3) {
      int count = 0;
      const CoralLights::Record *recs = CoralLights::Selected(&count);
      float p[3] = {x, y, z};
      LOGD(LOGCAT_TESTBRIDGE, "lightprobe: %d records for this frame\n", count);
      float best = 0.0f;
      int nearest = -1;
      for (int i = 0; i < count; i++) {
        const CoralLights::Record *r = &recs[i];
        float dx = r->pos[0] - x, dy = r->pos[1] - y, dz = r->pos[2] - z;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (nearest < 0 || d2 < best) {
          best = d2;
          nearest = i;
        }
        float range = r->range > 0.01f ? r->range : 0.01f;
        float t = 1.0f - d2 / (range * range);
        t = t < 0.0f ? 0.0f : t;
        float atten = t * t;
        // The direction from the point to the light, against an up normal, which
        // is the ground's case.
        float d = d2 > 1e-6f ? sqrtf(d2) : 1e-6f;
        float ndl = dz / d; // the light is above: its z minus the point's
        ndl = ndl < 0.0f ? 0.0f : ndl;
        LOGD(LOGCAT_TESTBRIDGE,
             "  light %2d type %d at %.1f %.1f %.1f  rgb %.2f %.2f %.2f  range "
             "%.1f intensity %.2f | dist %.1f  atten %.3f  ndl %.2f  term "
             "%.3f %.3f %.3f\n",
             i, r->type, r->pos[0], r->pos[1], r->pos[2], r->colour[0],
             r->colour[1], r->colour[2], r->range, r->intensity, d, atten, ndl,
             r->colour[0] * atten * ndl * r->intensity,
             r->colour[1] * atten * ndl * r->intensity,
             r->colour[2] * atten * ndl * r->intensity);
      }
      if (nearest >= 0)
        LOGD(LOGCAT_TESTBRIDGE,
             "lightprobe: nearest record %d at %.1f m, range %.1f m\n", nearest,
             sqrtf(best), recs[nearest].range);
    }
#endif
  } else if (strncmp(line, "texturenear ", 12) == 0) {
    // Which textures the atomics around a world point use: the lamp head's
    // material has to be named before it can be made emissive, and guessing it
    // from a TXD dump is guesswork.
#ifdef EXTENDED_PIPELINES
    float x, y, z, r;
    if (sscanf(line + 12, "%f %f %f %f", &x, &y, &z, &r) == 4) {
      CVector eye(x, y, z);
      int32 x0 = CWorld::GetSectorIndexX(eye.x - r);
      int32 x1 = CWorld::GetSectorIndexX(eye.x + r);
      int32 y0 = CWorld::GetSectorIndexY(eye.y - r);
      int32 y1 = CWorld::GetSectorIndexY(eye.y + r);
      int32 seen = 0;
      // The big buildings keep their own lists; a lamp post that is a building
      // model is there, not in a sector.
      for (int32 level = 0; level < NUM_LEVELS && seen < 80; level++) {
        for (CPtrNode *node = CWorld::GetBigBuildingList((eLevelName)level).first;
             node != nil && seen < 80; node = node->next) {
          CEntity *e = (CEntity *)node->item;
          if (e == nil)
            continue;
          CVector d = e->GetPosition() - eye;
          if (d.MagnitudeSqr() > r * r)
            continue;
          CBaseModelInfo *mi = CModelInfo::GetModelInfo(e->GetModelIndex());
          const char *model = mi ? mi->GetModelName() : "?";
          if (RwObjectGetType(e->m_rwObject) == rpCLUMP) {
            RpClump *clump = e->GetClump();
            if (clump != nil)
              FORLIST(lnk, clump->atomics) {
                rw::Atomic *a = rw::Atomic::fromClump(lnk);
                if (a != nil && a->geometry != nil)
                  for (rw::uint32 m = 0; m < a->geometry->matList.numMaterials; m++) {
                    rw::Material *mat = a->geometry->matList.materials[m];
                    LOGD(LOGCAT_TESTBRIDGE, "texturenear: %s -> %s\n", model,
                         mat && mat->texture ? mat->texture->name : "none");
                    seen++;
                  }
              }
          }
        }
      }
      for (int32 sy = y0; sy <= y1 && seen < 80; sy++) {
        for (int32 sx = x0; sx <= x1 && seen < 80; sx++) {
          CSector *sector = CWorld::FindSector(sx, sy);
          if (sector == nil)
            continue;
          for (int32 list = 0; list < NUMSECTORENTITYLISTS; list += 2) {
            for (CPtrNode *node = sector->m_lists[list].first; node != nil;
                 node = node->next) {
              CEntity *e = (CEntity *)node->item;
              if (e == nil)
                continue;
              CVector d = e->GetPosition() - eye;
              if (d.MagnitudeSqr() > r * r)
                continue;
              CBaseModelInfo *mi = CModelInfo::GetModelInfo(e->GetModelIndex());
              const char *model = mi ? mi->GetModelName() : "?";
              if (RwObjectGetType(e->m_rwObject) == rpCLUMP) {
                RpClump *clump = e->GetClump();
                if (clump != nil)
                  FORLIST(lnk, clump->atomics) {
                    rw::Atomic *a = rw::Atomic::fromClump(lnk);
                    if (a != nil && a->geometry != nil) {
                      for (rw::uint32 m = 0; m < a->geometry->matList.numMaterials; m++) {
                        rw::Material *mat = a->geometry->matList.materials[m];
                        LOGD(LOGCAT_TESTBRIDGE, "texturenear: %s -> %s\n", model,
                             mat && mat->texture ? mat->texture->name : "none");
                        seen++;
                      }
                    }
                  }
              } else if (RwObjectGetType(e->m_rwObject) == rpATOMIC) {
                RpAtomic *a = e->GetAtomic();
                if (a != nil && a->geometry != nil) {
                  for (rw::uint32 m = 0; m < a->geometry->matList.numMaterials; m++) {
                    rw::Material *mat = a->geometry->matList.materials[m];
                    LOGD(LOGCAT_TESTBRIDGE, "texturenear: %s -> %s\n", model,
                         mat && mat->texture ? mat->texture->name : "none");
                    seen++;
                  }
                }
              }
            }
          }
        }
      }
      LOGD(LOGCAT_TESTBRIDGE, "texturenear: %d materials within %.1f m\n", seen, r);
    }
#endif
  } else if (strncmp(line, "coral emitters ", 15) == 0) {
    // The globes' brightness, live: the acceptance pair is 4 against 0 in one
    // run, so the glow is the only difference between the two frames.
#ifdef EXTENDED_PIPELINES
    CoralLights::EmitterStrength = (float)atof(line + 15);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral emitters %.2f\n",
         CoralLights::EmitterStrength);
#endif
  } else if (strncmp(line, "coral lights ", 13) == 0) {
    // The light budget, live: 16 and 8 are the cost curve, 0 is lamps off and is
    // the frame the acceptance compares against.
#ifdef EXTENDED_PIPELINES
    CoralLights::MaxLights = atoi(line + 13);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral light budget %d\n",
         (int32)CoralLights::MaxLights);
#endif
  } else if (strncmp(line, "coral materialmaps ", 19) == 0) {
    // The standard set's master switch: the same seam, the same camera, the
    // packed maps and the emissive map on or off.
#ifdef EXTENDED_PIPELINES
    Coral::MaterialMaps = strcmp(line + 19, "on") == 0;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral material maps %s\n",
         Coral::MaterialMaps ? "on" : "off");
#endif
  } else if (strncmp(line, "coral materialao ", 17) == 0) {
    // How much of the occlusion channel reaches the ambient. 0 is "forced to
    // 1", which is the pair the AO half of the acceptance test is: one number
    // apart in the same run, so the two frames share everything else.
#ifdef EXTENDED_PIPELINES
    Coral::MaterialAO = (float)atof(line + 17);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral material ao %.2f\n",
         Coral::MaterialAO);
#endif
  } else if (strcmp(line, "coral materials") == 0) {
    // The tuning loop's other half: re-read materials/*.toml and drop the
    // textures they named, so the next frame is the file's.
#ifdef EXTENDED_PIPELINES
    int entries = CoralMaterials::Reload();
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: coral materials reloaded, %d entries, %d textures, "
         "albedo %d, packed %d, emissive %d\n",
         entries, CoralMaterials::TextureCount(), CoralMaterials::AlbedoCount(),
         CoralMaterials::PackedCount(), CoralMaterials::EmissiveMapCount());
#endif
  } else if (strncmp(line, "clock freeze ", 13) == 0) {
    // A pin that is re-sent is not a pin: the hour is a value the game keeps
    // advancing, so a pair ten seconds apart is ten game-minutes of sun. Frozen,
    // the same pair means "nothing is moving".
    const bool on = strcmp(line + 13, "on") == 0;
    CClock::Freeze(on);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: clock %s\n", on ? "frozen" : "running");
  } else if (strcmp(line, "coral textures") == 0) {
    // Which textures the frame actually draws and which table entry answers
    // each. A wall the table does not name has no way to look like the table's
    // work, and this says so with the texture's own name instead of leaving it
    // to be inferred from a delta that does not move.
#ifdef EXTENDED_PIPELINES
    CoralMaterials::TrackDraws(!CoralMaterials::TrackingDraws());
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral textures %s\n",
         CoralMaterials::TrackingDraws() ? "on" : "off");
#endif
  } else if (strcmp(line, "coral textures dump") == 0) {
#ifdef EXTENDED_PIPELINES
    int printed = CoralMaterials::ReportDraws(16);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral textures dumped, %d of 16\n",
         printed);
#endif
  } else if (strcmp(line, "coral textures dump all") == 0) {
    // Every name the interval drew, because the surface being asked about is
    // usually not the one drawn most often: a wall is one atomic and a lawn is
    // two thousand, and the top of a list is the lawn.
#ifdef EXTENDED_PIPELINES
    int printed = CoralMaterials::ReportDraws(0);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coral textures dumped, all %d\n",
         printed);
#endif
  } else if (strncmp(line, "weather ", 8) == 0) {
    CWeather::ForceWeatherNow((int16)atoi(line + 8));
  } else if (strncmp(line, "clouds ", 7) == 0) {
    // The cloud layer drifts with game time, so two runs of different length
    // photograph a different sky at the same clock. Pinning the two rotations
    // makes the cloud pattern a constant of the run instead of a stopwatch.
    float rotation = 0.0f;
    unsigned individual = 0;
    if (sscanf(line + 7, "%f %u", &rotation, &individual) == 2) {
      CClouds::CloudRotation = rotation;
      CClouds::IndividualRotation = individual;
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: clouds pinned at %.3f / %u\n", rotation, individual);
    }
  } else if (strcmp(line, "void") == 0 || strncmp(line, "void ", 5) == 0) {
    // The fill below the horizon where nothing was drawn: magenta makes an
    // empty region unmistakable in a screenshot. No argument toggles it.
    const char *arg = line[4] == '\0' ? "" : line + 5;
    if (arg[0] == '\0')
      gbShowVoidColour = !gbShowVoidColour;
    else
      gbShowVoidColour = strcmp(arg, "on") == 0;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: void colour %s\n",
         gbShowVoidColour ? "magenta" : "normal");
  } else if (strncmp(line, "wanted ", 7) == 0) {
    CPlayerPed *pp = (CPlayerPed *)FindPlayerPed();
    if (pp)
      pp->SetWantedLevel(atoi(line + 7));
  } else if (strcmp(line, "freemode") == 0) {
    // the R key on the start menu: the freeroam story
    StartStory("freeroam");
  } else if (strcmp(line, "campaign") == 0) {
    // the hand-written Vice City story (scripts/story/vice)
    StartStory("vice");
  } else if (strcmp(line, "start") == 0) {
    // the same thing NEW GAME does: the main story
    StartStory("main");
  } else if (strncmp(line, "story ", 6) == 0) {
    char name[64];
    if (sscanf(line + 6, "%63s", name) == 1)
      StartStory(name);
  } else if (strncmp(line, "save ", 5) == 0) {
    int slot = atoi(line + 5);
    RunLua("print(\"testbridge: save %d \" .. tostring(save.write(%d)))", slot,
           slot);
  } else if (strncmp(line, "load ", 5) == 0) {
    // load [story] <slot>: the story the save belongs to, then the restart
    // and the deferred read a normal load does
    char first[64] = {0};
    int slot = -1;
    if (sscanf(line + 5, "%63s %d", first, &slot) == 2) {
      CScriptManager::SelectStory(first);
    } else if (sscanf(line + 5, "%d", &slot) == 1) {
      // just a slot
    }
    if (slot > 0 && gGameState != GS_FRONTEND) {
      // in a running game the pause menu's load is the path that keeps
      // the world: menu open, page 1, Load game, the slot
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: load %d: use the menu's Load game from inside a game\n",
           slot);
    } else if (slot > 0) {
      DeferNewFormatLoad(slot);
      FrontEndMenuManager.m_bMenuActive = false;
      CTimer::EndUserPause();
      FrontEndMenuManager.m_bWantToRestart = true;
      if (gGameState == GS_PLAYING_GAME)
        FrontEndMenuManager.m_bWantToLoad = true;
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: load %s slot %d\n",
           CScriptManager::SelectedStory(), slot);
    } else
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: load needs a slot (1..100)\n");
  } else if (strcmp(line, "saves") == 0) {
    RunScript(
        "for _,v in ipairs(save.slots()) do print(string.format(\"testbridge: "
        "slot %d %s %d\", v.slot, v.mission or \"\", v.money)) end");
  } else if (strncmp(line, "give ", 5) == 0) {
    int weapon = 0, ammo = 1;
    if (sscanf(line + 5, "%d %d", &weapon, &ammo) >= 1)
      RunLua("cmd.GIVE_WEAPON_TO_PLAYER(0, %d, %d)", weapon, ammo);
  } else if (strncmp(line, "health ", 7) == 0) {
    RunLua("game.player():setHealth(%d)", atoi(line + 7));
  } else if (strncmp(line, "armour ", 7) == 0) {
    RunLua("game.player():setArmour(%d)", atoi(line + 7));
  } else if (strncmp(line, "hold ", 5) == 0) {
    char what[16], state[8];
    if (sscanf(line + 5, "%15s %7s", what, state) == 2) {
      bool on = strcmp(state, "on") == 0;
      if (strcmp(what, "forward") == 0)
        s_holdForward = on;
      else if (strcmp(what, "left") == 0)
        s_holdLeft = on;
      else if (strcmp(what, "right") == 0)
        s_holdRight = on;
      else
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: no hold called %s\n", what);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: hold %s %s\n", what, state);
    }
  } else if (strncmp(line, "fkey ", 5) == 0) {
    // a function key, which the game reads straight from the keyboard state
    // (the replay is F1/F2/F3); the bridge runs before the pads are updated,
    // so this is the same frame a real key press would land in
    int n = atoi(line + 5);
    if (n >= 0 && n < 12) {
      CPad::TempKeyState.F[n] = 255;
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: f%d\n", n + 1);
    }
  } else if (strcmp(line, "scripts") == 0) {
    CScriptManager::Load();
    CScriptManager::Dump();
  } else if (strncmp(line, "console run ", 12) == 0) {
    // the same path a typed line takes
    char result[1024];
    int32 handled = CLuaVM::RunCommand(line + 12, result, sizeof(result));
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: console run handled=%d %s\n", handled,
         handled < 0 ? result : "");
  } else if (strcmp(line, "console") == 0) {
    CLuaConsole::Toggle();
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: console %s\n",
         CLuaConsole::IsOpen() ? "open" : "closed");
  } else if (strcmp(line, "threads") == 0) {
    CScriptThreads::Dump();
  } else if (strcmp(line, "scripts reload") == 0) {
    CScriptManager::ReloadAll();
    CScriptManager::Dump();
  } else if (strncmp(line, "lua ", 4) == 0) {
    // the script system, driven from a test without a keyboard
    if (strncmp(line + 4, "run ", 4) == 0) {
      bool ok = CLuaVM::RunString(line + 8, "bridge", "bridge");
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: lua chunk %s\n",
           ok ? "ok" : "error");
    } else {
      bool ok = CLuaVM::RunFile(line + 4);
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: lua file %s %s\n", line + 4,
           ok ? "ok" : "error");
    }
  } else if (strncmp(line, "lod mode ", 9) == 0) {
    // The live switch, the same one the Display page does.
    LodGen::SwitchMode(strcmp(line + 9, "original") == 0 ? LOD_MODE_ORIGINAL
                                                         : LOD_MODE_GENERATED);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: lod mode %s\n",
         LodGen::Generated() ? "generated" : "original");
  } else if (strncmp(line, "coronas batch ", 14) == 0) {
    // The 2D effects pass: the batched renderer or one draw per sprite. Both
    // draw the same frame, so this is the switch a comparison shot uses.
    gbBatchedCoronas = strcmp(line + 14, "on") == 0;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coronas batch %s\n",
         gbBatchedCoronas ? "on" : "off");
  } else if (strncmp(line, "coronas field ", 14) == 0) {
    // A fixed field of test coronas in front of the camera, so a comparison
    // shot has the same sprites in it whatever the world streams: the
    // positions are worked out here, once, and every one of them is
    // registered again each frame like a map light.
    s_testCoronas = atoi(line + 14);
    if (s_testCoronas > 0) {
      CVector fwd(TheCamera.CamFrontXNorm, TheCamera.CamFrontYNorm, 0.0f);
      if (fwd.MagnitudeSqr() < 0.01f)
        fwd = CVector(0.0f, 1.0f, 0.0f);
      s_testCoronaFwd = fwd;
      s_testCoronaRight = CVector(fwd.y, -fwd.x, 0.0f);
      s_testCoronaOrigin = TheCamera.GetPosition() + 20.0f * fwd;
    }
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: coronas field %d\n", s_testCoronas);
  } else if (strcmp(line, "coronas") == 0) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: coronas batch on|off (%s, %d sprites in %d draws last "
         "frame)\n",
         gbBatchedCoronas ? "on" : "off", CCoronas::SpritesLastFrame,
         CCoronas::DrawsLastFrame);
  } else if (strncmp(line, "video ", 6) == 0) {
    VideoCommand(line + 6);
  } else if (strncmp(line, "lod levels", 10) == 0) {
    LodGen::DumpBake();
  } else if (strncmp(line, "lod chunks", 10) == 0) {
    LodGen::DumpChunks(24);
  } else if (strncmp(line, "lod tiles", 9) == 0) {
    // The old name of the same dump, so an existing script still works.
    LodGen::DumpChunks(24);
  } else if (strncmp(line, "debugmenu page ", 15) == 0) {
    DebugMenuSetPage(line + 15);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: debugmenu page %s\n", line + 15);
  } else if (strncmp(line, "debugmenu ", 10) == 0) {
    // The debug menu, open or shut, for a screenshot of a page.
    DebugMenuSetOpen(strcmp(line + 10, "on") == 0);
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: debugmenu %s\n", line + 10);
  } else if (strncmp(line, "lod show", 8) == 0) {
    // "lod show" prints the four switches, "lod show l1..l4 on|off" sets
    // one. The same bools the LOD page of the debug menu drives.
    const char *what = line + 8;
    while (*what == ' ')
      what++;
    int8 *target = nil;
    if (strncmp(what, "l1", 2) == 0)
      target = &LodGen::ShowLevel[0];
    else if (strncmp(what, "l2", 2) == 0)
      target = &LodGen::ShowLevel[1];
    else if (strncmp(what, "l3", 2) == 0)
      target = &LodGen::ShowLevel[2];
    else if (strncmp(what, "l4", 2) == 0)
      target = &LodGen::ShowLevel[3];

    if (target != nil) {
      const char *arg = what;
      while (*arg != '\0' && *arg != ' ')
        arg++;
      while (*arg == ' ')
        arg++;
      if (strncmp(arg, "on", 2) == 0)
        *target = 1;
      else if (strncmp(arg, "off", 3) == 0)
        *target = 0;
      else if (*arg != '\0')
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: lod show wants on or off, not %s\n", arg);
    } else if (*what != '\0') {
      LOGD(LOGCAT_TESTBRIDGE, "testbridge: no level called %s\n", what);
    }
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: lod show l1 %d l2 %d l3 %d l4 %d; "
         "last frame drew L1 %d L2 %d L3 %d L4 %d of %d chunks\n",
         (int)LodGen::ShowLevel[0], (int)LodGen::ShowLevel[1],
         (int)LodGen::ShowLevel[2], (int)LodGen::ShowLevel[3],
         LodGen::LastFrameDraws[0], LodGen::LastFrameDraws[1],
         LodGen::LastFrameDraws[2], LodGen::LastFrameDraws[3],
         LodGen::LastFrameChunks);
  } else if (strncmp(line, "water ", 6) == 0) {
    // The engine's own water, on or off: a scene switch like "void", for a
    // measurement that has to see what the chain has underneath it.
    extern bool gbDontRenderWater;
    gbDontRenderWater = strcmp(line + 6, "off") == 0;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: water %s\n",
         gbDontRenderWater ? "off" : "on");
  } else if (strcmp(line, "lod") == 0 || strcmp(line, "lod reset") == 0) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: lod %s on %s, %d chunks from %d land "
         "areas, %d chunk meshes (%d triangles, %.1f MB), %d pages (%.1f MB), "
         "baked in %.1f s, rings %.0f/%.0f/%.0f m on a %.0f m unit, last "
         "frame drew %d chunks in %.2f ms\n",
         LodGen::Generated() ? "generated" : "original",
         LodGen::Wanted() ? "true" : "false", LodGen::ChunkCount,
         LodGen::ComponentCount, LodGen::ChunkLevelsBuilt, LodGen::ChunkTris,
         (double)LodGen::ChunkBytes / (1024.0 * 1024.0), LodGen::AtlasPages,
         (double)LodGen::AtlasBytes / (1024.0 * 1024.0),
         (double)LodGen::BakeSeconds, (double)LodGen::Distance,
         (double)LodGen::FarDistance, (double)LodGen::CoarseDistance,
         (double)LodGen::ChunkUnit, LodGen::LastFrameChunks,
         (double)LodGen::LastFrameMs);
  } else if (strcmp(line, "models") == 0) {
    // which slot every definition ended up in, and how many had to move
    CModelRegistry::Dump();
  } else if (strcmp(line, "pools") == 0) {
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
  } else if (strncmp(line, "interp", 6) == 0) {
    InterpCommand(line + 6);
  } else if (strncmp(line, "wheel ", 6) == 0) {
    // put notches into the counter the mouse wheel fills, so both radio
    // directions can be driven from a test without a wheel
    char dir[8];
    int32 count = 1;
    if (sscanf(line + 6, "%7s %d", dir, &count) >= 1) {
      if (strcmp(dir, "down") == 0)
        count = -count;
      else if (strcmp(dir, "up") != 0)
        count = 0;
      if (count != 0) {
        CPad::GetPad(0)->AddMouseWheelNotches(count);
        LOGD(LOGCAT_TESTBRIDGE, "testbridge: wheel %s %d\n", dir,
             count < 0 ? -count : count);
      }
    }
  } else if (strcmp(line, "report") == 0) {
    // a report of the current state, without crashing the game
    WriteCrashDumpNow("report from the test bridge");
  } else if (strcmp(line, "quit") == 0) {
    RsGlobal.quit = true;
  } else if (strncmp(line, "vehtrace ", 9) == 0) {
    s_vehicleTrace = strcmp(line + 9, "on") == 0;
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: vehicle trace %s\n",
         s_vehicleTrace ? "on" : "off");
  } else if (strcmp(line, "help") == 0) {
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: state | shot | start | freemode | campaign | story "
         "<name> | save <slot> | load [story] <slot> | saves | give <weapon> "
         "[ammo] | health <n> | armour <n> | reload mods|level|restart | mod "
         "<name> on|off | tp x y z [h] | car <model> | veh spawn <model> [x y "
         "z heading] | veh enter|exit|delete | veh autopilot x y [speed]|off | "
         "veh repair|stop|info | veh speed <m/s> | veh drive <throttle> "
         "<steer> [brake] | veh handbrake|invuln on|off | cam pos x y z | cam "
         "look x y z | cam angle yaw [pitch] | cam rotate dyaw [dpitch] | cam "
         "raw on|off (matrix override instead of the free camera, culling "
         "tests only) | cam player x y z [yaw] [pitch] | cam orbit yaw pitch "
         "[dist] | cam "
         "freecam on|off | cam fov <deg> | cam off | player invuln on|off | "
         "player hover on|off | ped walk <heading> | ped stop | time <h> <m> | "
         "weather <n> | clouds <rotation> <individual> | wanted <n> | hold "
         "forward|left|right on|off | wheel "
         "up|down [n] | pools | interp [cull m] [bones on|off] [steps [n]] | "
         "interp cam steps [n] | lod [reset] / lod mode generated or original "
         "/ lod levels / lod chunks / lod show l1..l4 on|off | models | lua "
         "<file> | lua run <chunk> | scripts | scripts reload | opcodes | "
         "threads | console | console run <line> | report | map [zoom "
         "<size>|centre <x> <y>] | gps [marker <x> <y>|clear|reset] | menu "
         "[open|close|select n|page n|key k] | vehtrace on|off | coronas batch "
         "on|off | coronas field <n> | quit\n");
  } else {
    LOGD(LOGCAT_TESTBRIDGE, "testbridge: unknown command\n");
  }
}

// The test field: eight to a row, a row every six metres further along the
// view axis, every second one lifted, so overlapping sprites are on screen at
// once. Registered again every frame, exactly like a map light.
static void ApplyTestCoronas(void) {
  for (int i = 0; i < s_testCoronas; i++) {
    CVector pos = s_testCoronaOrigin +
                  s_testCoronaRight * (6.0f * ((i % 8) - 3.5f)) +
                  s_testCoronaFwd * (6.0f * (i / 8));
    pos.z += (i & 1) ? 2.0f : 0.0f;
    CCoronas::RegisterCorona(0x7F000000u + i, 255, 200, 120, 255, pos, 1.5f,
                             500.0f, CCoronas::TYPE_STAR, CCoronas::FLARE_NONE,
                             CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF,
                             CCoronas::STREAK_OFF, 0.0f);
  }
}

void TestBridgeProcess(void) {
  Init();
  if (!s_enabled)
    return;

  ApplyHeldInput();
  ApplyVehicleHold();
  ApplyAutopilot();
  ApplyCameraOrbit();
  // Every frame, not only when a command runs: a restart, a mode change or a
  // camera the game owns can drop the aim, and a test that reads a picture
  // long after the command was sent must still get the pose it asked for.
  AimFreeCamera();
  ApplyPlayerHover();
  ApplyPlayerViewWait();
  UpdateGroundSpeed();
  ApplyTestCoronas();

  // "vehtrace on": once a second, where every vehicle is and what it is
  // doing. A car that never moves is otherwise indistinguishable from one
  // that has not been told where to go.
  {
    static uint32 lastDump;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (s_vehicleTrace && now - lastDump >= 1000) {
      lastDump = now;
      CVehiclePool *pool = CPools::GetVehiclePool();
      for (int i = 0; pool != nil && i < pool->GetSize(); i++) {
        CVehicle *v = pool->GetSlot(i);
        if (v == nil)
          continue;
        CVector pos = v->GetPosition();
        CBaseModelInfo *mi = CModelInfo::GetModelInfo(v->GetModelIndex());
        LOGD(LOGCAT_TESTBRIDGE,
             "vehicle: %d %s %.1f %.1f %.1f speed %.2f status %d waypoint %d "
             "cruise %d driver %d static %d\n",
             pool->GetIndex(v), mi ? mi->GetModelName() : "?", pos.x, pos.y,
             pos.z, v->GetSpeed().Magnitude(), (int)v->GetStatus(),
             (int)v->AutoPilot.m_nCarMission, (int)v->AutoPilot.m_nCruiseSpeed,
             v->pDriver ? CPools::GetPedPool()->GetIndex(v->pDriver) : -1,
             v->bIsStaticWaitingForCollision ? 1 : 0);
      }
    }
  }

  char path[FILEMGR_PATH_SIZE];
  BridgePath(path, sizeof(path), "opencode-cmd.txt");

  // Take the file out of the way before reading it. Reading it and then
  // removing it by name loses a command that is written in between: the
  // harness writes, the game deletes, nothing runs, and it looks as if the
  // bridge had stopped listening.
  char pending[FILEMGR_PATH_SIZE];
  BridgePath(pending, sizeof(pending), "opencode-cmd.read");

  remove(pending);
  if (rename(path, pending) != 0)
    return; // nothing to do, or the writer still has it open

  FILE *f = fcaseopen(pending, "r");
  if (f != nil) {
    // a lua line the harness sends can be long; 256 split it in two and the
    // halves ran as separate commands
    char line[1024];
    while (fgets(line, sizeof(line), f))
      RunCommand(line);
    fclose(f);
    // a pose command read just now has to reach this frame's camera, not the
    // next one: CGame::Process runs after this function
    AimFreeCamera();
  }
  remove(pending);
}

// The populated street, for the migration: `peds N (M in view)` once a second,
// whatever pipeline is selected.
//
// Coral's own line (`coral coverage: ... peds N (M shaded)`) only exists when
// Coral owns the frame, and the reference the backends are compared against is
// D3D9 with Coral off - so without this line "P-full passed" means nothing.
//
// What M can honestly mean here: the pool count and the peds the camera could
// draw this frame, from the camera's own frustum. It cannot mean "an atomic left
// a pipeline", because the stock path has no per-atomic counter to read: every
// instanced atomic funnels through `drawInst_simple` in
// vendor/librw/src/d3d/d3d9render.cpp, which is the only place that proves a draw
// happened (one DrawIndexedPrimitive) and which does not know which ped it is.
// A backend that leaves a dummy pipe draws nothing there, so the miss shows up as
// M > 0 against no draws at all - say so when comparing, and if a per-ped shaded
// count is needed, the counter belongs at that choke point, not here.
static void CoverageLine(void) {
  static uint32 last;
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (now - last < 1000)
    return;
  last = now;

  CPedPool *pool = CPools::GetPedPool();
  if (pool == nil)
    return;

  RwCamera *camera = Scene.camera;
  RwMatrix *ltm = camera != nil ? RwFrameGetLTM(RwCameraGetFrame(camera)) : nil;
  float halfX = camera != nil ? camera->viewWindow.x : 0.0f;
  float halfY = camera != nil ? camera->viewWindow.y : 0.0f;

  int32 total = 0;
  int32 inView = 0;
  for (int32 i = 0; i < pool->GetSize(); i++) {
    if (pool->GetIsFree(i))
      continue;
    CPed *ped = pool->GetAt(i);
    if (ped == nil)
      continue;
    total++;
    if (ltm == nil || halfX <= 0.0f)
      continue;
    CVector d = ped->GetPosition();
    d.x -= ltm->pos.x;
    d.y -= ltm->pos.y;
    d.z -= ltm->pos.z;
    float forward = d.x * ltm->at.x + d.y * ltm->at.y + d.z * ltm->at.z;
    if (forward <= 0.0f)
      continue;
    float right = d.x * ltm->right.x + d.y * ltm->right.y + d.z * ltm->right.z;
    float up = d.x * ltm->up.x + d.y * ltm->up.y + d.z * ltm->up.z;
    // A metre of slack, so a ped on the edge of the frustum counts as in view:
    // this is a coverage reference, not a culling test.
    if (Abs(right) < halfX * forward + 1.0f &&
        Abs(up) < halfY * forward + 1.0f)
      inView++;
  }
  LOGD(LOGCAT_TESTBRIDGE, "testbridge: peds %d (%d in view)\n", total, inView);
}

void TestBridgeEndOfFrame(void) {
  if (!s_enabled)
    return;
  // The grid is read here, after the frame, so the map it samples is the one
  // this frame's camera built and not the one before a teleport.
  RunPendingGrid();
  CoverageLine();

  // A burst names its own files, one per rendered frame, so "every other frame
  // is wrong" can be counted rather than watched.
  if (s_shotName[0] == '\0' && s_burstRemaining > 0) {
    snprintf(s_shotName, sizeof(s_shotName), "opencode-burst%03d.png",
             s_burstIndex);
  }
  if (s_shotName[0] == '\0')
    return;
  {
    // The grab guard: a blank grab while the frame drew a world is a wrong
    // measurement, not a picture. The *file* is what is trusted, because a blank
    // 1280x720 PNG is under a kilobyte and a real one is hundreds: the grabbed
    // image's own statistics came back healthy on all 18 blank files of the first
    // stress run, so the loss is after the grab, in the write. Retry a few frames,
    // then fail the shot by name, and count both in every shutter line.
    extern float gGrabMean, gGrabStd;
    extern int32 gGrabWidth, gGrabHeight, gGrabDepth, gGrabStride;
    extern uint32 gGrabChecksum;
    extern void *gGrabPixels;
    extern float gGrabEdgeDark;
    extern int32 gGrabColours;
    extern float gGrabSky;
    int32 worldDrawn = Coral::NumDrawn[Coral::CORAL_CLASS_WORLD];
    // The light and the settings are read *before* the grab, because the grab is
    // slow on some backends and the clock runs a minute a second: a clock read
    // after a ten second readback states a time ten minutes later than the frame
    // it describes. The caster signature is the one thing a still camera cannot
    // excuse - the streamer handing the gather more of the world between two
    // shots of one pose - and the settings are in the line rather than in a
    // memory of the config, because a stale key reads as a renderer difference.
    {
      int32 casterCount = 0;
      uint32 casterSum = 0;
      CoralShadow::CasterSignature(&casterCount, &casterSum);
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: provenance clock %d:%02d | sun %.4f %.4f %.4f | settings "
           "normal %d maps %d ao %.2f | casters %d %08x\n",
           (int)CClock::ms_nGameClockHours, (int)CClock::ms_nGameClockMinutes,
           Coral::Lighting.sunDir[0], Coral::Lighting.sunDir[1],
           Coral::Lighting.sunDir[2], Coral::NormalMaps ? 1 : 0,
           Coral::MaterialMaps ? 1 : 0, Coral::MaterialAO, casterCount,
           (unsigned)casterSum);
    }
    RwGrabScreen(Scene.camera, s_shotName);
#if defined RW_VULKAN
    rw::vulkan::textureStats(&s_grabTextured, &s_grabUntextured, &s_grabAlbedoNil);
#endif
    char full[FILEMGR_PATH_SIZE + 255];
    strcpy(full, CFileMgr::GetRootDirName());
    strcat(full, s_shotName);
    long fileSize = 0;
    {
      FILE *f = fcaseopen(full, "rb");
      if (f) {
        fseek(f, 0, SEEK_END);
        fileSize = ftell(f);
        fclose(f);
      }
    }
    // The edge test is reported, not asserted: 112 of the 500-frame run's 123
    // retries were it rejecting frames that were fine, and the undrawn strip it
    // was written for is what the extent assertion catches now.
    bool blank = (gGrabMean < 2.0f || gGrabStd < 1.0f ||
                  (gGrabColours > 0 && gGrabColours < 9));
    // The size the frame was drawn into against the size it is presented in. A
    // client narrower than the swap chain leaves an undrawn strip, which is the
    // user's "flicker" and every "blank" file of the first stress runs; it is
    // asserted here, per shot, so it can never be measured through again.
    int32 clientW = RsGlobal.maximumWidth;
    int32 clientH = RsGlobal.maximumHeight;
    int32 swapW = 0, swapH = 0;
#if defined RW_VULKAN
    {
      uint32 w = 0, h = 0;
      rw::vulkan::windowExtent(&w, &h);
      swapW = (int32)w;
      swapH = (int32)h;
    }
#endif
    bool extentOk = (swapW == 0) || (clientW == swapW && clientH == swapH);
    if (!extentOk) {
      s_extentFailed++;
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: extent mismatch: client %dx%d, swapchain %dx%d: %s "
           "FAILED\n", clientW, clientH, swapW, swapH, s_shotName);
    }
    // Every shot states what the grab handed the encoder and what the file holds:
    // the two must agree, and when they do not the geometry says why.
    LOGD(LOGCAT_TESTBRIDGE,
         "testbridge: grab %dx%d depth %d stride %d mean %.1f std %.1f edge %.2f "
         "colours %d sum %08x pixels %p file %ld bytes | %s\n", gGrabWidth,
         gGrabHeight, gGrabDepth, gGrabStride, gGrabMean, gGrabStd,
         gGrabEdgeDark, gGrabColours, gGrabChecksum, gGrabPixels, fileSize,
         s_shotName);
    if (worldDrawn > 0 && (blank || !extentOk)) {
      s_grabsRetried++;
      // The geometry of what the encoder was handed, once per blank: a pitch or a
      // depth that does not match the buffer is a truncated image, and a
      // truncated image is a nearly empty file.
      static bool saidGeometry;
      if (!saidGeometry) {
        saidGeometry = true;
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: grab geometry %dx%d depth %d stride %d\n",
             gGrabWidth, gGrabHeight, gGrabDepth, gGrabStride);
      }
      if (s_shotRetries < 3) {
        s_shotRetries++;
        // Classified by the test that actually fired, in the order the guard
        // asks them: a dark right edge is reported but no longer retried, and a
        // frame can be both dark-edged and flat without being an edge retry.
        if (!extentOk)
          s_retriesExtent++;
        else if (gGrabMean < 2.0f || gGrabStd < 1.0f ||
                 (gGrabColours > 0 && gGrabColours < 9))
          s_retriesFlat++;
        else if (gGrabEdgeDark > 0.9f)
          s_retriesEdge++;
        else
          s_retriesFlat++;
        LOGD(LOGCAT_TESTBRIDGE,
             "testbridge: grab blank while world drawn (%d atomics, %ld bytes, "
             "mean %.2f std %.2f, edge %.2f, colours %d, extent %d); retry %d\n",
             worldDrawn, fileSize, gGrabMean, gGrabStd, gGrabEdgeDark,
             gGrabColours, extentOk ? 1 : 0, s_shotRetries);
        return; // keep the name: the next frame takes the shot again
      }
      s_grabsFailed++;
      LOGD(LOGCAT_TESTBRIDGE,
           "testbridge: grab blank while world drawn (%d atomics, %ld bytes, mean "
           "%.2f std %.2f): %s FAILED\n", worldDrawn, fileSize, gGrabMean,
           gGrabStd, s_shotName);
    }
    s_shotRetries = 0;
    s_grabClientW = clientW;
    s_grabClientH = clientH;
    s_grabSwapW = swapW;
    s_grabSwapH = swapH;
  }
  // The camera the frame was actually drawn from, not the one that was asked
  // for: this bridge's pose goes through the free camera or the matrix override,
  // both of which can lag an aim call, and two of tonight's "pairs" turned out to
  // be two different views. The shutter line therefore states the render
  // camera's own eye and forward, so a frame's pose is provable after the fact.
  float camX = 0.0f, camY = 0.0f, camZ = 0.0f, fwdX = 0.0f, fwdY = 0.0f,
        fwdZ = 0.0f;
  int32 casterBatches = 0, casterVerts = 0;
  CoralShadow::CasterStats(&casterBatches, &casterVerts);
  uint64 passes = 0, frames = 0, withoutPass = 0, clearsAfterDraw = 0;
#if defined RW_VULKAN
  rw::vulkan::frameStats(&passes, &frames, &withoutPass, &clearsAfterDraw);
#endif
  extern float gGrabSky;
  int32 rasterW = 0, rasterH = 0;
  if (Scene.camera != nil && RwCameraGetRaster(Scene.camera) != nil) {
    rasterW = RwRasterGetWidth(RwCameraGetRaster(Scene.camera));
    rasterH = RwRasterGetHeight(RwCameraGetRaster(Scene.camera));
  }
  if (Scene.camera != nil && RwCameraGetFrame(Scene.camera) != nil) {
    const RwMatrix *ltm = RwFrameGetLTM(RwCameraGetFrame(Scene.camera));
    camX = ltm->pos.x;
    camY = ltm->pos.y;
    camZ = ltm->pos.z;
    fwdX = ltm->at.x;
    fwdY = ltm->at.y;
    fwdZ = ltm->at.z;
  }
  LOGD(LOGCAT_TESTBRIDGE,
       "testbridge: %s written | world %d (%d shaded) vehicles %d (%d shaded) "
       "peds %d (%d shaded) props %d (%d shaded) over %.1f s | refused %d | "
       "ring overflows %d | time %d:%02d%s weather %d | debug view %d | "
       "cam %.2f %.2f %.2f at %.3f %.3f %.3f | grabs retried %d / failed %d | "
       "retries flat %d edge %d extent %d | "
       "extent client %dx%d raster %dx%d swapchain %dx%d fails %d | passes %llu "
       "frames %llu without pass %llu clears after draw %llu | textured %llu "
       "untextured %llu albedo nil %u | table gen %u entries %d normal %d | "
       "casters %d verts %d | sky %.1f %%\n",
       s_shotName, Coral::NumDrawn[Coral::CORAL_CLASS_WORLD],
       Coral::NumShaded[Coral::CORAL_CLASS_WORLD], Coral::NumDrawn[Coral::CORAL_CLASS_VEHICLE],
       Coral::NumShaded[Coral::CORAL_CLASS_VEHICLE], Coral::NumDrawn[Coral::CORAL_CLASS_PED],
       Coral::NumShaded[Coral::CORAL_CLASS_PED], Coral::NumDrawn[Coral::CORAL_CLASS_PROP],
       Coral::NumShaded[Coral::CORAL_CLASS_PROP],
       (double)Coral::CoverageWindowMs() / 1000.0, Coral::RefusedDraws(),
       Coral::RingOverflows(), (int)CClock::GetHours(), (int)CClock::GetMinutes(),
       CClock::Frozen() ? " frozen" : "",
       (int)CWeather::ForcedWeatherType, (int)Coral::DebugView,
       camX, camY, camZ, fwdX, fwdY, fwdZ, s_grabsRetried, s_grabsFailed,
       s_retriesFlat, s_retriesEdge, s_retriesExtent,
       s_grabClientW, s_grabClientH, rasterW, rasterH, s_grabSwapW, s_grabSwapH,
       s_extentFailed, (unsigned long long)passes, (unsigned long long)frames,
       (unsigned long long)withoutPass, (unsigned long long)clearsAfterDraw,
       (unsigned long long)s_grabTextured, (unsigned long long)s_grabUntextured,
       s_grabAlbedoNil, CoralMaterials::Generation(),
       CoralMaterials::EntryCount(), CoralMaterials::NormalCount(),
       casterBatches, casterVerts, 100.0f * gGrabSky);
  s_shotName[0] = '\0';
  if (s_burstRemaining > 0) {
    s_burstIndex++;
    s_burstRemaining--;
  }
}

#endif
