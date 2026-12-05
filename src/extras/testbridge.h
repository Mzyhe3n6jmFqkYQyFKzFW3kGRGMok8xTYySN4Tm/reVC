#ifndef __GTA_TESTBRIDGE_H__
#define __GTA_TESTBRIDGE_H__

#ifdef TESTBRIDGE

// Reads commands from <root>/opencode-cmd.txt once a frame and runs them, and
// takes a screenshot at the end of the frame when one was asked for. Off unless
// [Debug] TestBridge = 1 in revc.toml.
void TestBridgeProcess(void);
void TestBridgeEndOfFrame(void);

#else

#define TestBridgeProcess()
#define TestBridgeEndOfFrame()

#endif

#endif
