#ifndef __MODLOADER_H__
#define __MODLOADER_H__

// Folder based mod loading, in the spirit of the Mod Loader plugin but built
// into the engine: everything under modloader/<mod>/ is applied on top of the
// game without touching the original files.
//
//   modloader/<mod>/data/gta_vc.dat      extra IDE/IPL/COLFILE lines are merged
//                                        into the game's own list
//   modloader/<mod>/data/...             replaces the game file of that path
//   modloader/<mod>/models/...           dff/txd/col/ifp become loose models
//
// Mods are applied in folder name order, so a later folder wins.
class CModLoader
{
public:
	static void Initialise(void);
	static int  GetModCount(void);

	// True when a mod provides this game file; out receives its path.
	static bool Resolve(const char *path, char *out, int outSize);

	// Level files (gta_vc.dat) that add to the game's own one.
	static int  GetLevelFileCount(void);
	static const char *GetLevelFile(int index);

	// Register dff/txd/col/ifp from every mod as loose streaming files.
	static void RegisterLooseFiles(void);
};

#endif
