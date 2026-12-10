#include "common.h"

#include "Camera.h"
#include "DMAudio.h"
#include "Hud.h"
#include "OnscreenTimer.h"
#include "Replay.h"
#include "Timer.h"

void COnscreenTimer::Init() {
  m_bDisabled = false;
  m_bProcessed = false;
  for (uint32 i = 0; i < NUMONSCREENCOUNTERS; i++) {
    m_sCounters[i].m_nId = 0;
    m_sCounters[i].m_nValue = 0;

    for (uint32 j = 0; j < ARRAY_SIZE(m_sCounters[0].m_aCounterText); j++)
      m_sCounters[i].m_aCounterText[j] = '\0';
    m_sCounters[i].m_aCounterBuffer[0] = '\0';

    m_sCounters[i].m_nType = COUNTER_DISPLAY_NUMBER;
    m_sCounters[i].m_bCounterProcessed = false;
  }
  for (uint32 i = 0; i < NUMONSCREENCLOCKS; i++) {
    m_sClocks[i].m_nId = 0;
    m_sClocks[i].m_nValue = 0;

    for (uint32 j = 0; j < ARRAY_SIZE(m_sClocks[0].m_aClockText); j++)
      m_sClocks[i].m_aClockText[j] = '\0';
    m_sClocks[i].m_aClockBuffer[0] = '\0';

    m_sClocks[i].m_bClockProcessed = false;
    m_sClocks[i].m_bClockGoingDown = true;
  }
}

void COnscreenTimer::Process() {
  if (!CReplay::IsPlayingBack() && !m_bDisabled)
    for (uint32 i = 0; i < NUMONSCREENCLOCKS; i++)
      m_sClocks[i].Process();
}

void COnscreenTimer::ProcessForDisplay() {
  if (CHud::m_Wants_To_Draw_Hud) {
    m_bProcessed = false;
    for (uint32 i = 0; i < NUMONSCREENCLOCKS; i++) {
      m_sClocks[i].m_bClockProcessed = false;
      if (m_sClocks[i].m_nId != 0) {
        m_sClocks[i].ProcessForDisplayClock();
        m_sClocks[i].m_bClockProcessed = true;
        m_bProcessed = true;
      }
    }
    for (uint32 i = 0; i < NUMONSCREENCOUNTERS; i++) {
      m_sCounters[i].m_bCounterProcessed = false;
      if (m_sCounters[i].m_nId != 0) {
        m_sCounters[i].ProcessForDisplayCounter();
        m_sCounters[i].m_bCounterProcessed = true;
        m_bProcessed = true;
      }
    }
  }
}

void COnscreenTimer::ClearCounter(int32 id) {
  for (uint32 i = 0; i < NUMONSCREENCOUNTERS; i++) {
    if (id == m_sCounters[i].m_nId) {
      m_sCounters[i].m_nId = 0;
      m_sCounters[i].m_nValue = 0;
      m_sCounters[i].m_aCounterText[0] = '\0';
      m_sCounters[i].m_nType = COUNTER_DISPLAY_NUMBER;
      m_sCounters[i].m_bCounterProcessed = false;
    }
  }
}

void COnscreenTimer::ClearClock(int32 id) {
  for (uint32 i = 0; i < NUMONSCREENCLOCKS; i++)
    if (id == m_sClocks[i].m_nId) {
      m_sClocks[i].m_nId = 0;
      m_sClocks[i].m_nValue = 0;
      m_sClocks[i].m_aClockText[0] = '\0';
      m_sClocks[i].m_bClockProcessed = false;
      m_sClocks[i].m_bClockGoingDown = true;
    }
}

void COnscreenTimer::AddCounter(int32 id, int32 value, uint16 type,
                                const char *text, uint16 pos) {
  if (pos >= NUMONSCREENCOUNTERS)
    return;
  if (m_sCounters[pos].m_nId != 0)
    return;

  m_sCounters[pos].m_nId = id;
  m_sCounters[pos].m_nValue = value;
  if (text)
    snprintf(m_sCounters[pos].m_aCounterText,
             ARRAY_SIZE(m_sCounters[0].m_aCounterText), "%s", text);
  else
    m_sCounters[pos].m_aCounterText[0] = '\0';

  m_sCounters[pos].m_nType = type;
}

void COnscreenTimer::AddClock(int32 id, int32 value, const char *text,
                              bool bGoingDown) {
  for (uint32 i = 0; i < NUMONSCREENCLOCKS; i++) {
    if (m_sClocks[i].m_nId == 0) {
      m_sClocks[i].m_nId = id;
      m_sClocks[i].m_nValue = value;
      m_sClocks[i].m_bClockGoingDown = bGoingDown;
      if (text)
        snprintf(m_sClocks[i].m_aClockText,
                 ARRAY_SIZE(m_sClocks[0].m_aClockText), "%s", text);
      else
        m_sClocks[i].m_aClockText[0] = '\0';
      break;
    }
  }
}

bool COnscreenTimer::SetValue(int32 id, int32 value) {
  if (id == 0)
    return false;
  bool found = false;
  for (uint32 i = 0; i < NUMONSCREENCLOCKS; i++) {
    if (m_sClocks[i].m_nId == id) {
      m_sClocks[i].m_nValue = value;
      found = true;
    }
  }
  for (uint32 i = 0; i < NUMONSCREENCOUNTERS; i++) {
    if (m_sCounters[i].m_nId == id) {
      m_sCounters[i].m_nValue = value;
      found = true;
    }
  }
  return found;
}

bool COnscreenTimer::GetValue(int32 id, int32 *value) {
  if (id == 0)
    return false;
  for (uint32 i = 0; i < NUMONSCREENCLOCKS; i++) {
    if (m_sClocks[i].m_nId == id) {
      *value = m_sClocks[i].m_nValue;
      return true;
    }
  }
  for (uint32 i = 0; i < NUMONSCREENCOUNTERS; i++) {
    if (m_sCounters[i].m_nId == id) {
      *value = m_sCounters[i].m_nValue;
      return true;
    }
  }
  return false;
}

void COnscreenTimerEntry::Process() {
  if (m_nId == 0)
    return;

  // One tick's worth of time: this runs from CGame::Process, once per logic
  // tick. The frame delta belongs to the code that draws it, not to the clock.
  int32 oldTime = m_nValue;
  if (m_bClockGoingDown) {
    int32 newTime = oldTime - int32(CTimer::GetTimeStepInMilliseconds());
    m_nValue = newTime;
    if (newTime < 0) {
      m_nValue = 0;
      m_bClockProcessed = 0;
      m_nId = 0;
      m_aClockText[0] = 0;
    } else {
      int32 oldTimeSeconds = oldTime / 1000;
      if (oldTimeSeconds < 12 && newTime / 1000 != oldTimeSeconds &&
          !TheCamera.m_WideScreenOn) {
        DMAudio.PlayFrontEndSound(SOUND_CLOCK_TICK, newTime / 1000);
      }
    }
  } else
    m_nValue = oldTime + int32(CTimer::GetTimeStepInMilliseconds());
}

void COnscreenTimerEntry::ProcessForDisplayClock() {
  uint32 time = (uint32)m_nValue;
  sprintf(m_aClockBuffer, "%02d:%02d", time / 1000 / 60 % 100,
          time / 1000 % 60);
}

void COnscreenCounterEntry::ProcessForDisplayCounter() {
  sprintf(m_aCounterBuffer, "%d", m_nValue);
}
