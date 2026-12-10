#include "common.h"
#ifndef MASTER

#include "imgui.h"

#include "Timer.h"

#define MAX_TIMERS (50)
#define MAX_MS_COLLECTED (40)

// enables frame time output
#define FRAMETIME

struct sTimeBar {
  char name[20];
  float startTime;
  float endTime;
  int32 unk;
};

struct {
  sTimeBar Timers[MAX_TIMERS];
  uint32 count;
} TimerBar;
float MaxTimes[MAX_TIMERS];
float MaxFrameTime;

uint32 curMS;
uint32 msCollected[MAX_MS_COLLECTED];
#ifdef FRAMETIME
float FrameInitTime;
#endif

void tbInit() {
  TimerBar.count = 0;
  uint32 i = CTimer::GetFrameCounter() & 0x7F;
  if (i == 0) {
    do
      MaxTimes[i++] = 0.0f;
    while (i != MAX_TIMERS);
#ifdef FRAMETIME
    MaxFrameTime = 0.0f;
#endif
  }
#ifdef FRAMETIME
  FrameInitTime = (float)CTimer::GetCurrentTimeInCycles() /
                  (float)CTimer::GetCyclesPerFrame();
#endif
}

void tbStartTimer(int32 unk, Const char *name) {
  strcpy(TimerBar.Timers[TimerBar.count].name, name);
  TimerBar.Timers[TimerBar.count].unk = unk;
  TimerBar.Timers[TimerBar.count].startTime =
      (float)CTimer::GetCurrentTimeInCycles() /
      (float)CTimer::GetCyclesPerFrame();
  TimerBar.count++;
}

void tbEndTimer(Const char *name) {
  uint32 n = 1500;
  for (uint32 i = 0; i < TimerBar.count; i++) {
    if (strcmp(name, TimerBar.Timers[i].name) == 0)
      n = i;
  }
  assert(n != 1500);
  TimerBar.Timers[n].endTime = (float)CTimer::GetCurrentTimeInCycles() /
                               (float)CTimer::GetCyclesPerFrame();
}

float Diag_GetFPS() {
  return 39000.0f / (msCollected[(curMS - 1) % MAX_MS_COLLECTED] -
                     msCollected[curMS % MAX_MS_COLLECTED]);
}

// The timers used to be printed over the screen with the game font, which was
// unreadable on a bright scene; they are rows of the ImGui Debug window now.
// The columns stay the same: what the stage cost at its worst, and the frame's
// own worst time.
void tbDrawTimebars(void) {
#ifdef FRAMETIME
  float FrameEndTime = (float)CTimer::GetCurrentTimeInCycles() /
                       (float)CTimer::GetCyclesPerFrame();
#endif

  msCollected[(curMS++) % MAX_MS_COLLECTED] = RsTimer();

#ifndef FINAL
  for (uint32 i = 0; i < TimerBar.count; i++) {
    MaxTimes[i] = Max(MaxTimes[i], TimerBar.Timers[i].endTime -
                                       TimerBar.Timers[i].startTime);
    ImGui::Text("%-22s %.2f ms", &TimerBar.Timers[i].name[0], MaxTimes[i]);
  }

#ifdef FRAMETIME
  MaxFrameTime = Max(MaxFrameTime, FrameEndTime - FrameInitTime);
  ImGui::Text("%-22s %.2f ms", "Frame Time", MaxFrameTime);
#endif // FRAMETIME
#endif // !FINAL
}
#endif // !MASTER
