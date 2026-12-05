#include "common.h"
#include "Gps.h"
#include "Radar.h"
#include "Timer.h"
#include "PlayerInfo.h"
#include "Sprite2d.h"

bool CGps::ms_bEnabled = true;
bool CGps::ms_bHasTarget;
CPathNode *CGps::ms_aNodes[GPS_MAX_POINTS];
int16 CGps::ms_nNodes;
CVector CGps::ms_vecTarget;
CVector CGps::ms_vecStart;
uint32 CGps::ms_nLastSearch;

// A search every second is enough: the car nodes do not move, and the route is
// only wrong after the player left the road it starts on.
#define GPS_SEARCH_INTERVAL 1000
#define GPS_REROUTE_DISTANCE 80.0f
#define GPS_TARGET_CHANGE_DISTANCE 2.0f
// How far from the route a place may be and still have one. The search snaps to
// the closest node in the level, so without a limit a marker on an island with
// no paths would draw a road route from the mainland instead of a direct line.
#define GPS_START_SNAP_DISTANCE 200.0f
#define GPS_TARGET_SNAP_DISTANCE 300.0f

#define GPS_LINE_WIDTH 6.0f
#define GPS_ROUTE_COLOUR CRGBA(80, 200, 255, 235)
#define GPS_DIRECT_COLOUR CRGBA(255, 190, 90, 235)

void
CGps::Clear(void)
{
	ms_nNodes = 0;
	ms_bHasTarget = false;
}

void
CGps::Update(void)
{
	if (!ms_bEnabled || CRadar::TargetMarkerId == -1) {
		Clear();
		return;
	}

	const CVector target = CRadar::TargetMarkerPos;
	const CVector player = FindPlayerCentreOfWorld_NoSniperShift();
	const uint32 now = CTimer::GetTimeInMilliseconds();

	const bool targetChanged = !ms_bHasTarget ||
		(target - ms_vecTarget).MagnitudeSqr() > GPS_TARGET_CHANGE_DISTANCE * GPS_TARGET_CHANGE_DISTANCE;
	const bool movedAway = (player - ms_vecStart).MagnitudeSqr() > GPS_REROUTE_DISTANCE * GPS_REROUTE_DISTANCE;
	const bool due = now - ms_nLastSearch >= GPS_SEARCH_INTERVAL;

	// a failed search is retried on the interval, not every frame
	if (!targetChanged && (!due || (!movedAway && ms_nNodes > 0)))
		return;

	ms_nLastSearch = now;
	ms_vecTarget = target;
	ms_vecStart = player;
	ms_bHasTarget = true;
	ms_nNodes = 0;

	if (ThePaths.m_numPathNodes <= 0) {
		debug("gps: no path data in this level, drawing a direct line\n");
		return;
	}

	CPathNode *nodes[GPS_MAX_POINTS];
	int16 count = 0;
	ThePaths.DoPathSearch(PATH_CAR, ms_vecStart, -1, ms_vecTarget, nodes, &count, GPS_MAX_POINTS,
		FindPlayerVehicle(), nil, 999999.0f, -1);

	const bool startOffRoad = count < 2 ||
		(nodes[0]->GetPosition() - ms_vecStart).MagnitudeSqr() > GPS_START_SNAP_DISTANCE * GPS_START_SNAP_DISTANCE ||
		(nodes[count - 1]->GetPosition() - ms_vecTarget).MagnitudeSqr() > GPS_TARGET_SNAP_DISTANCE * GPS_TARGET_SNAP_DISTANCE;

	if (startOffRoad) {
		debug("gps: no road route to %f %f, drawing a direct line\n", target.x, target.y);
		return;
	}

	for (int16 i = 0; i < count; i++)
		ms_aNodes[i] = nodes[i];
	ms_nNodes = count;
	debug("gps: route %d nodes\n", count);
}

static void
DrawRouteLine(CVector2D a, CVector2D b, const CRGBA &col, float width)
{
	CVector2D dir(b.x - a.x, b.y - a.y);
	const float length = dir.Magnitude();
	if (length < 0.01f)
		return;

	const float nx = -dir.y / length * width * 0.5f;
	const float ny = dir.x / length * width * 0.5f;

	CSprite2d::DrawAnyRect(a.x + nx, a.y + ny, b.x + nx, b.y + ny, b.x - nx, b.y - ny, a.x - nx, a.y - ny,
		col, col, col, col);
}

// Keeps the part of the segment inside the radar disc, so the route does not
// run over the screen next to the radar.
static bool
ClipToRadar(CVector2D &a, CVector2D &b)
{
	const CVector2D d(b.x - a.x, b.y - a.y);
	const float A = d.x * d.x + d.y * d.y;
	if (A < 0.0001f)
		return a.x * a.x + a.y * a.y <= 1.0f;

	const float B = 2.0f * (a.x * d.x + a.y * d.y);
	const float C = a.x * a.x + a.y * a.y - 1.0f;
	const float disc = B * B - 4.0f * A * C;

	if (disc <= 0.0f)
		return C <= 0.0f;

	const float root = sqrtf(disc);
	float t0 = (-B - root) / (2.0f * A);
	float t1 = (-B + root) / (2.0f * A);
	if (t0 > t1) {
		const float t = t0;
		t0 = t1;
		t1 = t;
	}

	if (t0 < 0.0f) t0 = 0.0f;
	if (t1 > 1.0f) t1 = 1.0f;
	if (t1 <= t0)
		return false;

	const CVector2D start = a;
	a = CVector2D(start.x + d.x * t0, start.y + d.y * t0);
	b = CVector2D(start.x + d.x * t1, start.y + d.y * t1);
	return true;
}

static void
DrawRadarSegment(const CVector &from, const CVector &to, const CRGBA &col, float width)
{
	CVector2D in1, in2;
	CRadar::TransformRealWorldPointToRadarSpace(in1, CVector2D(from.x, from.y));
	CRadar::TransformRealWorldPointToRadarSpace(in2, CVector2D(to.x, to.y));

	if (!ClipToRadar(in1, in2))
		return;

	CVector2D screen1, screen2;
	CRadar::TransformRadarPointToScreenSpace(screen1, in1);
	CRadar::TransformRadarPointToScreenSpace(screen2, in2);
	DrawRouteLine(screen1, screen2, col, width);
}

void
CGps::DrawOnRadar(void)
{
	if (!ms_bEnabled || !ms_bHasTarget)
		return;

	const float width = SCREEN_SCALE_X(GPS_LINE_WIDTH);

	if (ms_nNodes >= 2) {
		for (int16 i = 0; i < ms_nNodes - 1; i++)
			DrawRadarSegment(ms_aNodes[i]->GetPosition(), ms_aNodes[i + 1]->GetPosition(), GPS_ROUTE_COLOUR, width);
		return;
	}

	// no road route: the marker still gets a direction
	DrawRadarSegment(FindPlayerCentreOfWorld_NoSniperShift(), ms_vecTarget, GPS_DIRECT_COLOUR, width);
}

void
CGps::DrawOnMenuMap(void)
{
	if (!ms_bEnabled || !ms_bHasTarget)
		return;

	const float width = SCREEN_SCALE_X(GPS_LINE_WIDTH);
	CVector2D from, to;

	if (ms_nNodes >= 2) {
		for (int16 i = 0; i < ms_nNodes - 1; i++) {
			CRadar::MenuMapWorldToScreen(from, CVector2D(ms_aNodes[i]->GetX(), ms_aNodes[i]->GetY()));
			CRadar::MenuMapWorldToScreen(to, CVector2D(ms_aNodes[i + 1]->GetX(), ms_aNodes[i + 1]->GetY()));
			DrawRouteLine(from, to, GPS_ROUTE_COLOUR, width);
		}
		return;
	}

	// no road route: the marker still gets a direction
	const CVector &player = FindPlayerCentreOfWorld_NoSniperShift();
	CRadar::MenuMapWorldToScreen(from, CVector2D(player.x, player.y));
	CRadar::MenuMapWorldToScreen(to, CVector2D(ms_vecTarget.x, ms_vecTarget.y));
	DrawRouteLine(from, to, GPS_DIRECT_COLOUR, width);
}
