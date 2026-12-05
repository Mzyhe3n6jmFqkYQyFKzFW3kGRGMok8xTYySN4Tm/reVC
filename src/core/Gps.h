#ifndef __GTA_GPS_H__
#define __GTA_GPS_H__

#include "PathFind.h"

#define GPS_MAX_POINTS 200

// A route from the player to the target marker, over the car path nodes, drawn
// on the radar and on the pause menu map. The target marker already exists; the
// engine only had no use for a route, so this is the same search the traffic and
// the cab mission run, from the player to the marker.
class CGps
{
public:
	static bool ms_bEnabled;
	static CPathNode *ms_aNodes[GPS_MAX_POINTS];
	static int16 ms_nNodes;
	static CVector ms_vecTarget;
	static CVector ms_vecStart;
	static uint32 ms_nLastSearch;

	// Runs the search again when the marker changed, the player left the road
	// the route starts on, or a second passed since the last one.
	static void Update(void);
	// The route is only valid for the frame it was searched in, so drawing it
	// again after a restart starts with nothing.
	static void Clear(void);

	static void DrawOnRadar(void);
	static void DrawOnMenuMap(void);
};

#endif
