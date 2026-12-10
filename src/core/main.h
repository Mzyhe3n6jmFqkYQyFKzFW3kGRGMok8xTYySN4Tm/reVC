#ifndef __GTA_MAIN_H__
#define __GTA_MAIN_H__

#ifndef FINAL
// defined in RwHelpder.cpp
void PushRendergroup(const char *name);
void PopRendergroup(void);
#define PUSH_RENDERGROUP(str) PushRendergroup(str)
#define POP_RENDERGROUP() PopRendergroup()
#else
#define PUSH_RENDERGROUP(str)
#define POP_RENDERGROUP()
#endif

struct GlobalScene {
  RpWorld *world;
  RwCamera *camera;
};
extern GlobalScene Scene;

extern uint8 work_buff[55000];
extern char gString[256];
extern char gString2[512];
extern wchar gUString[256];
extern wchar gUString2[256];
extern bool gbPrintShite;
extern bool gbModelViewer;
#ifdef TIMEBARS
extern bool gbShowTimebars;
// The per-stage timers, drawn as rows of the ImGui Debug window.
void tbDrawTimebars(void);
#else
#define gbShowTimebars false
#endif

// The camera mode name, filled by CCam::PrintMode when "Print Debug Code" is
// on; the ImGui Debug window prints it.
extern char gCamDebugModeName[64];

class CSprite2d;
bool DoRWStuffStartOfFrame(int16 TopRed, int16 TopGreen, int16 TopBlue,
                           int16 BottomRed, int16 BottomGreen, int16 BottomBlue,
                           int16 Alpha);
bool DoRWStuffStartOfFrame_Horizon(int16 TopRed, int16 TopGreen, int16 TopBlue,
                                   int16 BottomRed, int16 BottomGreen,
                                   int16 BottomBlue, int16 Alpha);
void DoRWStuffEndOfFrame(void);
void InitialiseGame(void);
void LoadingScreen(const char *str1, const char *str2,
                   const char *splashscreen);
void LoadingIslandScreen(const char *levelName);
CSprite2d *LoadSplash(const char *name);
void DestroySplashScreen(void);
Const char *GetLevelSplashScreen(int level);
Const char *GetRandomSplashScreen(void);
void LittleTest(void);
void ValidateVersion();
void ResetLoadingScreenBar(void);
#ifndef MASTER
void TheModelViewer(void);
#endif

bool LoadINISettings();
void SaveINISettings();
void LoadINIControllerSettings();
void SaveINIControllerSettings();

#ifdef NEW_RENDERER
extern bool gbNewRenderer;
bool FredIsInFirstPersonCam(void);
#endif

// The Debug window. debugmenu.cpp saves the position with the other settings;
// main.cpp draws it because the zone table lives there.
extern int32 gDebugInfoWindowX;
extern int32 gDebugInfoWindowY;

#ifdef NO_MOVIES
extern bool gbNoMovies;
#endif

#endif // __GTA_MAIN_H__
