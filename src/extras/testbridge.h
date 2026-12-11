#ifndef __GTA_TESTBRIDGE_H__
#define __GTA_TESTBRIDGE_H__

#ifdef TESTBRIDGE

// Reads commands from <root>/opencode-cmd.txt once a frame and runs them, and
// takes a screenshot at the end of the frame when one was asked for. Off unless
// [Debug] TestBridge = 1 in revc.toml.
void TestBridgeProcess(void);
void TestBridgeEndOfFrame(void);
// Applies the `cam` command's override, if there is one. Called from Idle()
// after CGame::Process and before anything is culled or drawn.
void TestBridgeCameraOverride(void);
// Writes [Debug] TestBridge back. The key is read straight from the file by this
// module, so without this the save drops it and the next run cannot be driven.
void TestBridgeSaveSettings(void);

#else

#define TestBridgeProcess()
#define TestBridgeEndOfFrame()
#define TestBridgeCameraOverride()
#define TestBridgeSaveSettings()

#endif

#endif
