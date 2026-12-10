#ifndef __GTA_DEBUG_H__
#define __GTA_DEBUG_H__

// The debug drawings that are left: 3D lines (collision, paths, script debug)
// are geometry and stay, everything that was text went to ImGui - the log is
// the console, the menu is the debug menu.
class CDebug {
  enum {
    MAX_DEBUG_LINES = 100,
  };

  struct Line {
    CVector p1, p2;
    uint32 c1, c2;
  };
  static Line ms_aLines[MAX_DEBUG_LINES];
  static int ms_nLines;

public:
  static void AddLine(CVector p1, CVector p2, uint32 c1, uint32 c2);
  static void DrawLines(void);
};

extern bool gbDebugStuffInRelease;

#endif // __GTA_DEBUG_H__
