#include "common.h"
#include "Gps.h"
#include "Radar.h"
#include "Timer.h"
#include "PlayerInfo.h"
#include "Sprite2d.h"

bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);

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

// How the route is coloured: [Radar] RouteColour and DirectRouteColour in
// revc.toml are 0xRRGGBB, and the alpha is the line's own, so a value from the
// file can never make the route disappear.
#define GPS_LINE_ALPHA 235
#define GPS_ROUTE_COLOUR_DEFAULT 0xFF69B4  // the pink the map page asks for
#define GPS_DIRECT_COLOUR_DEFAULT 0xFFBE5A // the orange the direct line had

static uint32 ms_nRouteColour = GPS_ROUTE_COLOUR_DEFAULT;
static uint32 ms_nDirectColour = GPS_DIRECT_COLOUR_DEFAULT;
static bool ms_bColoursRead;

static CRGBA
LineColour(uint32 rgb)
{
	return CRGBA((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, GPS_LINE_ALPHA);
}

void
CGps::LoadSettings(void)
{
	if (ms_bColoursRead)
		return;
	ms_bColoursRead = true;

	uint32 value;
	if (ReadSettingFromFile("revc.toml", "Radar", "RouteColour", &value))
		ms_nRouteColour = value & 0xFFFFFF;
	if (ReadSettingFromFile("revc.toml", "Radar", "DirectRouteColour", &value))
		ms_nDirectColour = value & 0xFFFFFF;
}

uint32
CGps::RouteColour(void)
{
	LoadSettings();
	return ms_nRouteColour;
}

uint32
CGps::DirectRouteColour(void)
{
	LoadSettings();
	return ms_nDirectColour;
}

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

// The route is one line, so it is built as one. A quad per segment only meets
// the next at the centre line: that leaves a notch on the outside of every
// turn and a seam along the shared edge where the two quads' alpha is blended
// twice. This collects the visible screen points and emits a single triangle
// strip with mitred joints, so two segments share their outer and inner edges
// exactly - one continuous line at any angle, and every pixel drawn once.

// a clipped segment adds a point where it enters the disc, so two per node
#define GPS_MAX_RUN_POINTS (GPS_MAX_POINTS * 2 + 2)
// a turn sharper than this is cut off instead of running out to a spike: the
// mitre is capped at four half-widths, and no road route comes close to it
#define GPS_MITER_LIMIT 0.25f
// two points closer than half a pixel have no direction to give the line
#define GPS_MIN_POINT_DISTANCE_SQR 0.25f
// the route left the radar disc between two segments when the clipped start
// of the second one is more than a pixel away from the end of the first
#define GPS_RUN_BREAK_DISTANCE_SQR 1.0f

static CVector2D sRunPoints[GPS_MAX_RUN_POINTS];
static int sRunCount;
static float sRunPositions[GPS_MAX_RUN_POINTS * 2];
static RwIm2DVertex sRunVertices[GPS_MAX_RUN_POINTS * 2];

static void
AddRunPoint(const CVector2D &p)
{
	if (sRunCount > 0 &&
		(sRunPoints[sRunCount - 1] - p).MagnitudeSqr() < GPS_MIN_POINT_DISTANCE_SQR)
		return;
	if (sRunCount < GPS_MAX_RUN_POINTS)
		sRunPoints[sRunCount++] = p;
}

// Draws the points collected so far and starts a new run.
static void
FlushRoute(const CRGBA &col, float width)
{
	const int count = sRunCount;
	sRunCount = 0;
	if (count < 2)
		return;

	const float half = width * 0.5f;
	CVector2D dir[GPS_MAX_RUN_POINTS];
	CVector2D nrm[GPS_MAX_RUN_POINTS];
	CVector2D base[GPS_MAX_RUN_POINTS];
	CVector2D off[GPS_MAX_RUN_POINTS];

	for (int i = 0; i < count - 1; i++) {
		dir[i] = sRunPoints[i + 1] - sRunPoints[i];
		dir[i].Normalise();
		nrm[i] = CVector2D(-dir[i].y, dir[i].x);
	}

	// both ends go half a line width past the last point, so the line ends in
	// a square cap instead of stopping at its centre
	base[0] = sRunPoints[0] - dir[0] * half;
	base[count - 1] = sRunPoints[count - 1] + dir[count - 2] * half;
	for (int i = 1; i < count - 1; i++)
		base[i] = sRunPoints[i];

	off[0] = nrm[0] * half;
	off[count - 1] = nrm[count - 2] * half;
	for (int i = 1; i < count - 1; i++) {
		CVector2D m = nrm[i - 1] + nrm[i];
		const float length = m.Magnitude();
		if (length < 0.0001f) {
			// the line doubles back on itself: there is no miter to make
			off[i] = nrm[i] * half;
			continue;
		}
		m = m / length;
		float facing = DotProduct2D(m, nrm[i - 1]);
		if (facing < GPS_MITER_LIMIT)
			facing = GPS_MITER_LIMIT;
		off[i] = m * (half / facing);
	}

	int n = 0;
	for (int i = 0; i < count; i++) {
		sRunPositions[n * 2 + 0] = base[i].x + off[i].x;
		sRunPositions[n * 2 + 1] = base[i].y + off[i].y;
		n++;
		sRunPositions[n * 2 + 0] = base[i].x - off[i].x;
		sRunPositions[n * 2 + 1] = base[i].y - off[i].y;
		n++;
	}

	CSprite2d::SetVertices(sRunVertices, n, sRunPositions, col);
	RwIm2DRenderPrimitive(rwPRIMTYPETRISTRIP, sRunVertices, n);
}

// The strip flips its winding with every vertex, so both sides of the line
// have to be drawn; the radar and the HUD draw with the cull mode of whatever
// ran before them.
static uint32
BeginRouteDraw(const CRGBA &col)
{
	uint32 cull;
	RwRenderStateGet(rwRENDERSTATECULLMODE, &cull);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEFLAT);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)(col.a != 255));
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
	return cull;
}

static void
EndRouteDraw(uint32 cull)
{
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)(uintptr)cull);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
	RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEGOURAUD);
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

// Adds one segment of the route on the radar to the run being drawn. A segment
// that leaves the disc ends the run, and one that comes back into view starts
// a new one, so the strip never jumps across a part that is not there.
static void
AddRadarSegment(const CVector &from, const CVector &to, const CRGBA &col,
                float width)
{
	CVector2D in1, in2;
	CRadar::TransformRealWorldPointToRadarSpace(in1, CVector2D(from.x, from.y));
	CRadar::TransformRealWorldPointToRadarSpace(in2, CVector2D(to.x, to.y));

	if (!ClipToRadar(in1, in2)) {
		FlushRoute(col, width);
		return;
	}

	CVector2D screen1, screen2;
	CRadar::TransformRadarPointToScreenSpace(screen1, in1);
	CRadar::TransformRadarPointToScreenSpace(screen2, in2);

	// the route left the disc between this segment and the last one
	if (sRunCount > 0 &&
		(sRunPoints[sRunCount - 1] - screen1).MagnitudeSqr() >= GPS_RUN_BREAK_DISTANCE_SQR)
		FlushRoute(col, width);

	AddRunPoint(screen1);
	AddRunPoint(screen2);
}

void
CGps::DrawOnRadar(void)
{
	if (!ms_bEnabled || !ms_bHasTarget)
		return;

	const float width = SCREEN_SCALE_X(GPS_LINE_WIDTH);
	const CRGBA colour = LineColour(ms_nNodes >= 2 ? RouteColour() : DirectRouteColour());
	const uint32 cull = BeginRouteDraw(colour);

	if (ms_nNodes >= 2) {
		for (int16 i = 0; i < ms_nNodes - 1; i++)
			AddRadarSegment(ms_aNodes[i]->GetPosition(), ms_aNodes[i + 1]->GetPosition(), colour, width);
	} else {
		// no road route: the marker still gets a direction
		AddRadarSegment(FindPlayerCentreOfWorld_NoSniperShift(), ms_vecTarget, colour, width);
	}

	FlushRoute(colour, width);
	EndRouteDraw(cull);
}

void
CGps::DrawOnMenuMap(void)
{
	if (!ms_bEnabled || !ms_bHasTarget)
		return;

	const float width = SCREEN_SCALE_X(GPS_LINE_WIDTH);
	const CRGBA colour = LineColour(ms_nNodes >= 2 ? RouteColour() : DirectRouteColour());
	const uint32 cull = BeginRouteDraw(colour);
	CVector2D from, to;

	if (ms_nNodes >= 2) {
		for (int16 i = 0; i < ms_nNodes - 1; i++) {
			CRadar::MenuMapWorldToScreen(from, CVector2D(ms_aNodes[i]->GetX(), ms_aNodes[i]->GetY()));
			CRadar::MenuMapWorldToScreen(to, CVector2D(ms_aNodes[i + 1]->GetX(), ms_aNodes[i + 1]->GetY()));
			AddRunPoint(from);
			AddRunPoint(to);
		}
	} else {
		// no road route: the marker still gets a direction
		const CVector &player = FindPlayerCentreOfWorld_NoSniperShift();
		CRadar::MenuMapWorldToScreen(from, CVector2D(player.x, player.y));
		CRadar::MenuMapWorldToScreen(to, CVector2D(ms_vecTarget.x, ms_vecTarget.y));
		AddRunPoint(from);
		AddRunPoint(to);
	}

	FlushRoute(colour, width);
	EndRouteDraw(cull);
}
