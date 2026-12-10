#include "common.h"
#include "Gps.h"
#include "Radar.h"
#include "Timer.h"
#include "PlayerInfo.h"
#include "Sprite2d.h"
#include <chrono>

bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);

bool CGps::ms_bEnabled = true;
bool CGps::ms_bHasTarget;
CPathNode *CGps::ms_aNodes[GPS_MAX_POINTS];
int16 CGps::ms_nNodes;
CVector CGps::ms_vecTarget;
CVector CGps::ms_vecStart;
uint32 CGps::ms_nLastSearch;
int32 CGps::ms_nDrawPoints;
int32 CGps::ms_nDrawVertices;
float CGps::ms_fDrawLastMs;
float CGps::ms_fDrawTotalMs;
uint32 CGps::ms_nDrawFrames;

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

// The route's width and colour are its own and do not change with the radar's
// zoom: the strip is built in screen space from this many pixels (scaled for
// the resolution, like every other HUD measurement), so the widest radar range
// and the largest region draw the same line as the narrowest.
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

// the player and the marker are the route's two ends, on top of its nodes
#define GPS_MAX_ROUTE_POINTS (GPS_MAX_POINTS + 2)
// a clipped segment adds a point where it enters the disc, so two per point
#define GPS_MAX_RUN_POINTS (GPS_MAX_ROUTE_POINTS * 2)
// a turn sharper than this is cut off instead of running out to a spike: the
// mitre is capped at four half-widths, and no road route comes close to it
#define GPS_MITER_LIMIT 0.25f
// two points closer than half a pixel have no direction to give the line
#define GPS_MIN_POINT_DISTANCE_SQR 0.25f
// the route left the radar disc between two segments when the clipped start
// of the second one is more than a pixel away from the end of the first
#define GPS_RUN_BREAK_DISTANCE_SQR 1.0f

// The world points, the radar points and the strip's buffers are fixed arrays:
// the route can be hundreds of nodes and this runs every frame, so nothing is
// allocated per frame and nothing grows with the length of the route. A point
// is turned into radar space once and used by the two segments it joins.
static CVector sRouteWorld[GPS_MAX_ROUTE_POINTS];
static CVector2D sRouteRadar[GPS_MAX_ROUTE_POINTS];
static int sRouteCount;

// one run point becomes a vertex on each side of the line
#define GPS_MAX_RUN_VERTICES (GPS_MAX_RUN_POINTS * 2)
static CVector2D sRunPoints[GPS_MAX_RUN_POINTS];
static int sRunCount;
static float sRunPositions[GPS_MAX_RUN_VERTICES * 2];
static RwIm2DVertex sRunVertices[GPS_MAX_RUN_VERTICES];

// the strip is mitred in these, in place
static CVector2D sRunDir[GPS_MAX_RUN_POINTS];
static CVector2D sRunNrm[GPS_MAX_RUN_POINTS];
static CVector2D sRunBase[GPS_MAX_RUN_POINTS];
static CVector2D sRunOff[GPS_MAX_RUN_POINTS];

// The radar's disc in screen space, from the radar's own transform, taken once
// per HUD draw. It is zero for the pause menu map, which is a window on the
// world and has no disc to cut to.
static float sDiscX, sDiscY, sDiscRadiusX, sDiscRadiusY;

static void
AddRunPoint(const CVector2D &p)
{
	if (sRunCount > 0 &&
		(sRunPoints[sRunCount - 1] - p).MagnitudeSqr() < GPS_MIN_POINT_DISTANCE_SQR)
		return;
	if (sRunCount < GPS_MAX_RUN_POINTS)
		sRunPoints[sRunCount++] = p;
}

static CVector2D
RadarToScreen(const CVector2D &in)
{
	CVector2D out;
	CRadar::TransformRadarPointToScreenSpace(out, in);
	return out;
}

// Pushes the strip back inside the disc. Cutting the centre line is not enough
// for that on its own: the strip is a line wide, so the last point on the edge
// still puts half the width - and the mitre of a sharp turn, up to four half
// widths - past it. Every vertex outside is pulled along the ray from the disc's
// centre onto its edge, which cuts the line exactly at the circle the radar is
// masked with; a vertex already inside is left where it is, so the shape of the
// line away from the edge does not change.
static void
ClampRunPointsToDisc(int count)
{
	if (sDiscRadiusX <= 0.0f || sDiscRadiusY <= 0.0f)
		return;

	for (int i = 0; i < count; i++) {
		float *const p = &sRunPositions[i * 2];
		const float u = (p[0] - sDiscX) / sDiscRadiusX;
		const float v = (p[1] - sDiscY) / sDiscRadiusY;
		const float d = u * u + v * v;
		if (d <= 1.0f)
			continue;
		const float k = 1.0f / sqrtf(d);
		p[0] = sDiscX + u * k * sDiscRadiusX;
		p[1] = sDiscY + v * k * sDiscRadiusY;
	}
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

	for (int i = 0; i < count - 1; i++) {
		sRunDir[i] = sRunPoints[i + 1] - sRunPoints[i];
		sRunDir[i].Normalise();
		sRunNrm[i] = CVector2D(-sRunDir[i].y, sRunDir[i].x);
	}

	// both ends go half a line width past the last point, so the line ends in
	// a square cap instead of stopping at its centre
	sRunBase[0] = sRunPoints[0] - sRunDir[0] * half;
	sRunBase[count - 1] = sRunPoints[count - 1] + sRunDir[count - 2] * half;
	for (int i = 1; i < count - 1; i++)
		sRunBase[i] = sRunPoints[i];

	sRunOff[0] = sRunNrm[0] * half;
	sRunOff[count - 1] = sRunNrm[count - 2] * half;
	for (int i = 1; i < count - 1; i++) {
		CVector2D m = sRunNrm[i - 1] + sRunNrm[i];
		const float length = m.Magnitude();
		if (length < 0.0001f) {
			// the line doubles back on itself: there is no miter to make
			sRunOff[i] = sRunNrm[i] * half;
			continue;
		}
		m = m / length;
		float facing = DotProduct2D(m, sRunNrm[i - 1]);
		if (facing < GPS_MITER_LIMIT)
			facing = GPS_MITER_LIMIT;
		sRunOff[i] = m * (half / facing);
	}

	int n = 0;
	for (int i = 0; i < count; i++) {
		sRunPositions[n * 2 + 0] = sRunBase[i].x + sRunOff[i].x;
		sRunPositions[n * 2 + 1] = sRunBase[i].y + sRunOff[i].y;
		n++;
		sRunPositions[n * 2 + 0] = sRunBase[i].x - sRunOff[i].x;
		sRunPositions[n * 2 + 1] = sRunBase[i].y - sRunOff[i].y;
		n++;
	}

	ClampRunPointsToDisc(n);

	CSprite2d::SetVertices(sRunVertices, n, sRunPositions, col);
	RwIm2DRenderPrimitive(rwPRIMTYPETRISTRIP, sRunVertices, n);
	CGps::ms_nDrawVertices += n;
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

// Keeps the part of a radar-space segment that is inside the disc, so the route
// is not even built where the radar is not. Radar space is the world turned and
// scaled by the radar's range around the radar's origin, so the unit circle here
// is a circle in the world too: this is the same cut as clipping in world
// space, made on points the screen needs anyway. A segment with both ends inside
// costs two magnitudes and no square root, and one that misses the disc a few
// multiplies and no square root either.
static bool
ClipToDisc(CVector2D &a, CVector2D &b)
{
	const bool aInside = a.MagnitudeSqr() <= 1.0f;
	if (aInside && b.MagnitudeSqr() <= 1.0f)
		return true;

	const CVector2D d(b.x - a.x, b.y - a.y);
	const float A = d.x * d.x + d.y * d.y;
	if (A < 0.0001f)
		return aInside; // a point has nowhere to cross

	const float B = 2.0f * (a.x * d.x + a.y * d.y);
	const float C = a.x * a.x + a.y * a.y - 1.0f;
	const float disc = B * B - 4.0f * A * C;

	if (disc <= 0.0f)
		return false;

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

// Adds one segment of the route, given in radar space, to the run being drawn.
// A segment that leaves the disc ends the run, and one that comes back into
// view starts a new one, so the strip never jumps across a part that is not
// there.
static void
AddRadarSegment(const CVector2D &from, const CVector2D &to, const CRGBA &col,
                float width)
{
	CVector2D in1 = from, in2 = to;
	if (!ClipToDisc(in1, in2)) {
		FlushRoute(col, width);
		return;
	}

	const CVector2D screen1 = RadarToScreen(in1);
	const CVector2D screen2 = RadarToScreen(in2);

	// the route left the disc between this segment and the last one
	if (sRunCount > 0 &&
		(sRunPoints[sRunCount - 1] - screen1).MagnitudeSqr() >= GPS_RUN_BREAK_DISTANCE_SQR)
		FlushRoute(col, width);

	AddRunPoint(screen1);
	AddRunPoint(screen2);
}

// The route in the world: the player, the car path nodes and the marker. The
// two ends are what the strip used to be missing - the first node is on the road
// the search snapped to and the last one is short of the marker, so the line
// began away from the player and ended away from the target. The nodes are only
// there when there is a road route; otherwise the two ends are the direct line.
static void
BuildRoutePoints(void)
{
	int n = 0;
	sRouteWorld[n++] = FindPlayerCentreOfWorld_NoSniperShift();
	if (CGps::ms_nNodes >= 2)
		for (int16 i = 0; i < CGps::ms_nNodes && n < GPS_MAX_ROUTE_POINTS - 1; i++)
			sRouteWorld[n++] = CGps::ms_aNodes[i]->GetPosition();
	sRouteWorld[n++] = CGps::ms_vecTarget;
	sRouteCount = n;
}

void
CGps::DrawOnRadar(void)
{
	if (!ms_bEnabled || !ms_bHasTarget)
		return;

	ms_nDrawPoints = 0;
	ms_nDrawVertices = 0;
	const auto started = std::chrono::steady_clock::now();

	const float width = SCREEN_SCALE_X(GPS_LINE_WIDTH);
	const CRGBA colour = LineColour(ms_nNodes >= 2 ? RouteColour() : DirectRouteColour());
	const uint32 cull = BeginRouteDraw(colour);

	CRadar::GetRadarDiscScreenSpace(sDiscX, sDiscY, sDiscRadiusX, sDiscRadiusY);
	BuildRoutePoints();
	ms_nDrawPoints = sRouteCount;

	for (int i = 0; i < sRouteCount; i++)
		CRadar::TransformRealWorldPointToRadarSpace(sRouteRadar[i],
			CVector2D(sRouteWorld[i].x, sRouteWorld[i].y));

	// the marker is a blip and the radar clamps blips into the disc, so the
	// route ends where that icon is drawn instead of off the radar
	CRadar::LimitRadarPoint(sRouteRadar[sRouteCount - 1]);

	for (int i = 0; i < sRouteCount - 1; i++)
		AddRadarSegment(sRouteRadar[i], sRouteRadar[i + 1], colour, width);

	FlushRoute(colour, width);
	EndRouteDraw(cull);

	ms_fDrawLastMs = std::chrono::duration<float, std::milli>(
		std::chrono::steady_clock::now() - started).count();
	ms_fDrawTotalMs += ms_fDrawLastMs;
	ms_nDrawFrames++;
}

void
CGps::DrawOnMenuMap(void)
{
	if (!ms_bEnabled || !ms_bHasTarget)
		return;

	const float width = SCREEN_SCALE_X(GPS_LINE_WIDTH);
	const CRGBA colour = LineColour(ms_nNodes >= 2 ? RouteColour() : DirectRouteColour());
	const uint32 cull = BeginRouteDraw(colour);

	// the pause menu map is a window on the world, not a disc: the route is
	// drawn whole and what is off the screen is culled by the renderer
	sDiscRadiusX = 0.0f;
	sDiscRadiusY = 0.0f;

	BuildRoutePoints();
	for (int i = 0; i < sRouteCount - 1; i++) {
		CVector2D from, to;
		CRadar::MenuMapWorldToScreen(from, CVector2D(sRouteWorld[i].x, sRouteWorld[i].y));
		CRadar::MenuMapWorldToScreen(to, CVector2D(sRouteWorld[i + 1].x, sRouteWorld[i + 1].y));
		AddRunPoint(from);
		AddRunPoint(to);
	}

	FlushRoute(colour, width);
	EndRouteDraw(cull);
}
