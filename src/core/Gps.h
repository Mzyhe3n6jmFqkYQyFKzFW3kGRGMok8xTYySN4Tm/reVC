#ifndef __GTA_GPS_H__
#define __GTA_GPS_H__

#include "PathFind.h"

#define GPS_MAX_POINTS 200

// A route from the player to the target marker, over the car path nodes, drawn
// on the radar and on the pause menu map. The target marker already exists; the
// engine only had no use for a route, so this is the same search the traffic
// and the cab mission run, from the player to the marker. When there is no road
// route (a marker on a map with no path data, or off the road network) a direct
// line is drawn instead, so the marker always has a direction.
class CGps {
public:
  static bool ms_bEnabled;
  static bool ms_bHasTarget; // a marker was seen, even if no route was found
  static CPathNode *ms_aNodes[GPS_MAX_POINTS];
  static int16 ms_nNodes; // 0 or 1 means "draw the direct line"
  static CVector ms_vecTarget;
  static CVector ms_vecStart;
  static uint32 ms_nLastSearch;

  // Runs the search again when the marker changed, the player left the road
  // the route starts on, or a second passed since the last one.
  static void Update(void);
  static void Clear(void);

  // [Radar] RouteColour / DirectRouteColour, 0xRRGGBB, read once from
  // revc.toml and written back by SaveINISettings. The line keeps its alpha.
  static void LoadSettings(void);
  static uint32 RouteColour(void);
  static uint32 DirectRouteColour(void);

  static void DrawOnRadar(void);
  static void DrawOnMenuMap(void);

  // What the last draw of the route on the radar made of the route and what it
  // cost: the points that went in, the vertices that came out, the call's own
  // time in milliseconds and the same summed up for the average. Read back by
  // the test bridge's "gps" command; nothing in the game uses them.
  static int32 ms_nDrawPoints;
  static int32 ms_nDrawVertices;
  static float ms_fDrawLastMs;
  static float ms_fDrawTotalMs;
  static uint32 ms_nDrawFrames;
};

#endif
