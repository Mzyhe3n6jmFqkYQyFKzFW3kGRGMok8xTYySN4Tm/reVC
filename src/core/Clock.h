#ifndef __GTA_CLOCK_H__
#define __GTA_CLOCK_H__

class CClock {
public:
  static uint8 ms_nGameClockHours;
  static uint8 ms_nGameClockMinutes;
  static uint16 ms_nGameClockSeconds;
  static uint8 ms_Stored_nGameClockHours;
  static uint8 ms_Stored_nGameClockMinutes;
  static uint16 ms_Stored_nGameClockSeconds;
  static uint32 ms_nMillisecondsPerGameMinute;
  static uint32 ms_nLastClockTick;
  static uint32 ms_nRateRunning;
  static bool ms_bClockHasBeenStored;

  static void Initialise(uint32 scale);
  static void Update(void);
  static void SetGameClock(uint8 h, uint8 m);
  // Freezing the clock is what makes a pair a pair: a re-sent hour is a value
  // the game keeps advancing, and the sun moves with it. With the rate at 0
  // the hour stands still and every gate that compares two frames means
  // "nothing is moving" instead of "nothing is moving yet".
  static void Freeze(bool on);
  static bool Frozen(void);
  static int32 GetGameClockMinutesUntil(uint8 h, uint8 m);
  static bool GetIsTimeInRange(uint8 h1, uint8 h2);
  static void StoreClock(void);
  static void RestoreClock(void);

  static uint8 GetHours(void) { return ms_nGameClockHours; }
  static uint8 GetMinutes(void) { return ms_nGameClockMinutes; }
  static int16 GetSeconds(void) { return ms_nGameClockSeconds; }

  static uint8 &GetHoursRef(void) { return ms_nGameClockHours; }
  static uint8 &GetMinutesRef(void) { return ms_nGameClockMinutes; }
};

#endif // __GTA_CLOCK_H__
