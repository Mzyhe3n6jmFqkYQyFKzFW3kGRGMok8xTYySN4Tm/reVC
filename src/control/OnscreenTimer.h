#ifndef __GTA_ONSCREENTIMER_H__
#define __GTA_ONSCREENTIMER_H__

enum {
  COUNTER_DISPLAY_NUMBER,
  COUNTER_DISPLAY_BAR,
};

// The clock in the corner of the HUD and the counters beside it.
//
// A script shows a number, and the timer owns both halves of it: the id the
// script knows it by, and the value on screen. The byte code had the script's
// shared variable space hold the number and the timer point into that space by
// byte offset; neither the space nor the byte code it came from exists any
// more (the variable space is gamefiles/scripts/core/vars.lua, which is Lua's).
// The id is what a converted script passes as "the variable" - the slot it
// keeps the number in - so a save can name a timer without a byte offset that
// means nothing.
//
// The value is owned here and moved into by the script's own writes
// (gamefiles/scripts/core/timers.lua over game.setOnscreenTimerValue), so a
// script that reads its variable reads what the clock shows, the way the byte
// code's one cell did.
class COnscreenTimerEntry {
public:
  int32 m_nId;          // the script's id for this clock; 0 = no clock here
  int32 m_nValue;       // milliseconds on the clock
  char m_aClockText[10];
  char m_aClockBuffer[40];
  bool m_bClockProcessed;
  bool m_bClockGoingDown;

  void Process();
  void ProcessForDisplayClock();
};

class COnscreenCounterEntry {
public:
  int32 m_nId;          // the script's id for this counter; 0 = no counter
  int32 m_nValue;       // the number the counter shows
  char m_aCounterText[10];
  uint16 m_nType;
  char m_aCounterBuffer[40];
  bool m_bCounterProcessed;

  void ProcessForDisplayCounter();
};

class COnscreenTimer {
public:
  COnscreenTimerEntry m_sClocks[NUMONSCREENCLOCKS];
  COnscreenCounterEntry m_sCounters[NUMONSCREENCOUNTERS];
  bool m_bProcessed;
  bool m_bDisabled;

  void Init();
  void Process();
  void ProcessForDisplay();

  void ClearCounter(int32 id);
  void ClearClock(int32 id);

  void AddCounter(int32 id, int32 value, uint16 type, const char *text,
                  uint16 pos);
  void AddClock(int32 id, int32 value, const char *text, bool bGoingDown);

  // The number a script writes to a variable one of the timers shows. False
  // when no timer has that id, which is the usual case: most variables are not
  // on the HUD.
  bool SetValue(int32 id, int32 value);
  // The number a timer shows, into `value`. False when no timer has that id.
  bool GetValue(int32 id, int32 *value);
};

#endif // __GTA_ONSCREENTIMER_H__
