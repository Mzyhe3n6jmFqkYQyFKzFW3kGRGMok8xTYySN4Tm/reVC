#ifndef __GTA_TIMER_H__
#define __GTA_TIMER_H__

class CTimer {

  static uint32 m_snTimeInMilliseconds;
  static uint32 m_snTimeInMillisecondsPauseMode;
  static uint32 m_snTimeInMillisecondsNonClipped;
  static uint32 m_snPreviousTimeInMilliseconds;
  static uint32 m_FrameCounter;
  // Counts rendered frames, one per CTimer::Update. m_FrameCounter counts
  // logic ticks, which is what gameplay code wants, but rendering runs every
  // frame: a render pass that splits its work over N frames by the tick
  // counter would do the same split N times in a row. Render-side
  // amortisations use this one.
  static uint32 m_RenderFrameCounter;
  static float ms_fTimeScale;
  static float ms_fTimeStep;
  static float ms_fTimeStepNonClipped;
#ifdef FIX_BUGS
  static uint32 m_LogicalFrameCounter;
  static uint32 m_LogicalFramesPassed;
#endif
  // Fixed rate simulation: the game logic always advances in whole 1/30 s
  // steps, no matter how fast the frame rate is. Rendering still happens
  // every frame.
  static bool m_bLogicTick;
  static float m_fFrameDelta;    // real seconds elapsed since the last frame
  static float m_fLogicFraction; // 0..1, how far we are into the next tick
  // How many simulation steps the world moves in during one logic tick. 1 is
  // the plain 30 Hz world; more divides the tick into that many steps, so the
  // physics runs at a fixed 30 * steps Hz whatever the frame rate is.
  static int m_PhysicsSteps;
  static int m_PhysicsStepsSetting;

public:
  static bool m_UserPause;
  static bool m_CodePause;

  static bool GetLogicTick(void) { return m_bLogicTick; }
  static float GetFrameDelta(void) { return m_fFrameDelta; }
  static float GetLogicFraction(void) { return m_fLogicFraction; }
  static int GetPhysicsSteps(void) { return m_PhysicsSteps; }

  static const float &GetTimeStep(void) { return ms_fTimeStep; }
  static void SetTimeStep(float ts) { ms_fTimeStep = ts; }
  static float GetTimeStepInSeconds() { return ms_fTimeStep / 50.0f; }
  static uint32 GetTimeStepInMilliseconds() {
    return ms_fTimeStep / 50.0f * 1000.0f;
  }
  // The real time the last frame took. GetTimeStepInMilliseconds is one logic
  // tick, which is right inside a tick but not for something drawn once per
  // frame: at a high frame rate that would run several times too fast.
  static float GetFrameDeltaInMilliseconds(void) {
    return m_fFrameDelta * 1000.0f;
  }
  // The same, in the units GetTimeStep uses (a 30 Hz tick is 1.6667), for the
  // per-frame counters that were written against a tick count.
  static float GetFrameDeltaInTimeSteps(void) { return m_fFrameDelta * 50.0f; }
  // How many 30 Hz logic ticks the last frame took: 1 at 30 fps, 0.125 at
  // 240 fps. A counter that stepped once per drawn frame in the 30 fps game
  // has to step this much, and not GetFrameDeltaInTimeSteps(), which is 5/3 of
  // it because a time step is 1/50 s and a tick is 1/30 s.
  static float GetFrameDeltaInTicks(void) { return m_fFrameDelta * 30.0f; }
  static const float &GetTimeStepNonClipped(void) {
    return ms_fTimeStepNonClipped;
  }
  static float GetTimeStepNonClippedInSeconds(void) {
    return ms_fTimeStepNonClipped / 50.0f;
  }
  static float GetTimeStepNonClippedInMilliseconds(void) {
    return ms_fTimeStepNonClipped / 50.0f * 1000.0f;
  }
  static void SetTimeStepNonClipped(float ts) { ms_fTimeStepNonClipped = ts; }
  static const uint32 &GetFrameCounter(void) { return m_FrameCounter; }
  static void SetFrameCounter(uint32 fc) { m_FrameCounter = fc; }
  static const uint32 &GetRenderFrameCounter(void) {
    return m_RenderFrameCounter;
  }
  static const uint32 &GetTimeInMilliseconds(void) {
    return m_snTimeInMilliseconds;
  }
  static void SetTimeInMilliseconds(uint32 t) { m_snTimeInMilliseconds = t; }
  static uint32 GetTimeInMillisecondsNonClipped(void) {
    return m_snTimeInMillisecondsNonClipped;
  }
  static void SetTimeInMillisecondsNonClipped(uint32 t) {
    m_snTimeInMillisecondsNonClipped = t;
  }
  static uint32 GetTimeInMillisecondsPauseMode(void) {
    return m_snTimeInMillisecondsPauseMode;
  }
  static void SetTimeInMillisecondsPauseMode(uint32 t) {
    m_snTimeInMillisecondsPauseMode = t;
  }
  static uint32 GetPreviousTimeInMilliseconds(void) {
    return m_snPreviousTimeInMilliseconds;
  }
  static void SetPreviousTimeInMilliseconds(uint32 t) {
    m_snPreviousTimeInMilliseconds = t;
  }
  static const float &GetTimeScale(void) { return ms_fTimeScale; }
  static void SetTimeScale(float ts) { ms_fTimeScale = ts; }
  static uint32 GetCyclesPerFrame();

  static bool GetIsPaused() { return m_UserPause || m_CodePause; }
  static bool GetIsUserPaused() { return m_UserPause; }
  static bool GetIsCodePaused() { return m_CodePause; }
  static void SetCodePause(bool pause) { m_CodePause = pause; }

  static void Initialise(void);
  static void Shutdown(void);
  static void Update(void);
  static void Suspend(void);
  static void Resume(void);
  static uint32 GetCyclesPerMillisecond(void);
  static uint32 GetCurrentTimeInCycles(void);
  static bool GetIsSlowMotionActive(void);
  static void Stop(void);
  static void StartUserPause(void);
  static void EndUserPause(void);

#ifdef FIX_BUGS
  static float GetDefaultTimeStep(void) { return 50.0f / 30.0f; }
  static float GetTimeStepFix(void) {
    return GetTimeStep() / GetDefaultTimeStep();
  }
  static uint32 GetLogicalFrameCounter(void) { return m_LogicalFrameCounter; }
  static uint32 GetLogicalFramesPassed(void) { return m_LogicalFramesPassed; }
#endif
};

#endif // __GTA_TIMER_H__
