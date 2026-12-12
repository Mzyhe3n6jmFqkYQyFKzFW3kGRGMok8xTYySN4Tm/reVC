#define WITHD3D
#include "common.h"
#include "crossplatform.h"

#ifdef EXTENDED_PIPELINES

#include "Coronas.h"
#include "Automobile.h"
#include "FileMgr.h"
#include "ModelInfo.h"
#include "Pools.h"
#include "Vehicle.h"
#include "VehicleModelInfo.h"
#include "DamageManager.h"
#include "PlayerInfo.h"
#include "Timecycle.h"
#include "Timer.h"
#include "coral.h"
#include "CoralLights.h"

namespace CoralLights {

/*
 * data/lights.toml is read with a small parser instead of the engine's scalar
 * settings reader because a light is a table, not a key. The format is one
 * [[light]] table per light; a key that is absent keeps its default, which is
 * what makes a one-line light possible:
 *
 *   [[light]]
 *   pos = [12.0, -840.0, 1.5]
 *
 * The parser is deliberately forgiving: an unknown key is ignored, a malformed
 * line is skipped, and a file that is not there at all is not an error. A light
 * is data, and data that does not parse should not stop the game.
 */

enum { MAX_AUTHORED = 256, MAX_CANDIDATES = MAX_AUTHORED + 64 };

static Record authored[MAX_AUTHORED];
static int numAuthored;

int32 MaxLights = MAX_LIGHTS;

// How bright the small emissive body drawn at a light record is: the multiplier
// on the record's own colour before it reaches the frame. Above 1.0 on purpose -
// in a night frame the emitter should be the one thing that reaches the HDR
// target's highlights, so the bloom has something real to grow around.
float EmitterStrength = 4.0f;

static void Defaults(Record *r) {
  r->type = TYPE_POINT;
  r->pos[0] = r->pos[1] = r->pos[2] = 0.0f;
  r->colour[0] = r->colour[1] = r->colour[2] = 1.0f;
  r->range = 10.0f;
  r->intensity = 1.0f;
  r->dir[0] = 0.0f;
  r->dir[1] = 0.0f;
  r->dir[2] = -1.0f;
  r->inner = 15.0f;
  r->outer = 30.0f;
}

// "[1.0, 2.0, 3.0]" -> three floats. Fewer values than asked for leave the
// rest of the array untouched, so a two-component colour keeps its blue.
static int ParseArray(const char *s, float *out, int max) {
  const char *p = s;
  while (*p != '\0' && *p != '[')
    p++;
  if (*p != '[')
    return 0;
  p++;
  int n = 0;
  while (*p != '\0' && *p != ']' && n < max) {
    while (*p == ' ' || *p == '\t' || *p == ',')
      p++;
    if (*p == ']' || *p == '\0')
      break;
    char *end = nil;
    float v = (float)strtod(p, &end);
    if (end == p)
      break;
    out[n++] = v;
    p = end;
  }
  return n;
}

static void ParseType(const char *value, Record *r) {
  while (*value == ' ' || *value == '\t')
    value++;
  if (cpstricmp(value, "\"spot\"") == 0 || cpstricmp(value, "spot") == 0)
    r->type = TYPE_SPOT;
  else if (cpstricmp(value, "\"directional\"") == 0 ||
           cpstricmp(value, "directional") == 0 ||
           cpstricmp(value, "\"sun\"") == 0)
    r->type = TYPE_DIRECTIONAL;
  else if (*value == '2')
    r->type = TYPE_DIRECTIONAL;
  else if (*value == '1')
    r->type = TYPE_SPOT;
  else
    r->type = TYPE_POINT;
}

// One "key = value" line. `line` is already trimmed and comment-free.
static void ParseKey(Record *r, char *line) {
  char *eq = strchr(line, '=');
  if (eq == nil)
    return;
  *eq = '\0';
  char *key = line;
  char *keyEnd = eq;
  while (keyEnd > key && (keyEnd[-1] == ' ' || keyEnd[-1] == '\t'))
    keyEnd--;
  *keyEnd = '\0';
  while (*key == ' ' || *key == '\t')
    key++;

  char *value = eq + 1;
  while (*value == ' ' || *value == '\t')
    value++;

  float v[3];
  if (strcmp(key, "pos") == 0 || strcmp(key, "position") == 0) {
    if (ParseArray(value, v, 3) == 3) {
      r->pos[0] = v[0];
      r->pos[1] = v[1];
      r->pos[2] = v[2];
    }
  } else if (strcmp(key, "color") == 0 || strcmp(key, "colour") == 0) {
    int n = ParseArray(value, v, 3);
    for (int i = 0; i < n; i++)
      r->colour[i] = v[i];
  } else if (strcmp(key, "dir") == 0 || strcmp(key, "direction") == 0) {
    if (ParseArray(value, v, 3) == 3) {
      r->dir[0] = v[0];
      r->dir[1] = v[1];
      r->dir[2] = v[2];
    }
  } else if (strcmp(key, "range") == 0 || strcmp(key, "radius") == 0) {
    r->range = (float)strtod(value, nil);
  } else if (strcmp(key, "intensity") == 0) {
    r->intensity = (float)strtod(value, nil);
  } else if (strcmp(key, "inner") == 0) {
    r->inner = (float)strtod(value, nil);
  } else if (strcmp(key, "outer") == 0) {
    r->outer = (float)strtod(value, nil);
  } else if (strcmp(key, "type") == 0) {
    ParseType(value, r);
  }
}

static bool StartsTable(const char *line) {
  return line[0] == '[' && line[1] == '[' &&
         strncmp(line, "[[light]]", 9) == 0;
}

static void LoadFile(void) {
  static char buffer[32 * 1024];
  numAuthored = 0;
  if (CFileMgr::LoadFile("data/lights.toml", (uint8 *)buffer, sizeof(buffer), "r") <= 0) {
    LOGD(LOGCAT_DEFAULT,
         "coral lights: no data/lights.toml, the sky and the 2dfx lights are "
         "the only light\n");
    return;
  }

  char *line = buffer;
  Record *current = nil;
  while (*line != '\0' && numAuthored < MAX_AUTHORED) {
    char *end = line;
    while (*end != '\0' && *end != '\n' && *end != '\r')
      end++;
    char saved = *end;
    *end = '\0';

    // Comments are cut before anything else, so a '#' inside a value cannot
    // swallow the line's meaning.
    char *hash = strchr(line, '#');
    if (hash != nil)
      *hash = '\0';

    while (*line == ' ' || *line == '\t')
      line++;
    char *trim = line + strlen(line);
    while (trim > line && (trim[-1] == ' ' || trim[-1] == '\t'))
      trim--;
    *trim = '\0';

    if (*line != '\0') {
      if (StartsTable(line)) {
        if (numAuthored < MAX_AUTHORED) {
          current = &authored[numAuthored++];
          Defaults(current);
        }
      } else if (current != nil) {
        ParseKey(current, line);
      }
    }

    if (saved == '\0')
      break;
    line = end + 1;
    // A CRLF line ends at the \r; skip it.
    if (*line == '\n')
      line++;
  }

  LOGD(LOGCAT_DEFAULT, "coral lights: data/lights.toml, %d records\n",
       numAuthored);
}

void Init(void) { LoadFile(); }

int AuthoredCount(void) { return numAuthored; }

struct Candidate {
  Record rec;
  float dist;
};

static float DistSqr(const float a[3], const float b[3]) {
  float x = a[0] - b[0];
  float y = a[1] - b[1];
  float z = a[2] - b[2];
  return x * x + y * y + z * z;
}

/*
 * The 2dfx records this frame's entities registered, waiting for the next Select.
 *
 * They are the authored lamp data - position, colour, radius - and they are gone
 * from the engine's own model the moment the frame is over, so they are copied
 * here as they are made. A ring of MAX_EFFECT_LIGHTS is enough for the street
 * within a frame's streaming radius; a lamp that does not fit is one the frame's
 * sixteen slots would not have had room for either.
 */
enum { MAX_EFFECT_LIGHTS = 192 };
static Record effectLights[MAX_EFFECT_LIGHTS];
static int numEffectLights;

void AddEffectLight(const float pos[3], const float colour[3], float range,
                    float intensity) {
  if (numEffectLights >= MAX_EFFECT_LIGHTS)
    return;
  Record &r = effectLights[numEffectLights++];
  Defaults(&r);
  r.type = TYPE_POINT;
  for (int i = 0; i < 3; i++) {
    r.pos[i] = pos[i];
    r.colour[i] = colour[i];
  }
  // A lamp with no point light of its own (range 0 is the engine's "fog only")
  // still has to light its own pavement now that the sprite and the pool are
  // gone, so it gets a street-lamp radius rather than nothing.
  r.range = range > 0.5f ? range : 12.0f;
  r.intensity = intensity;
}

// What the frame's selection was, for Covers() and the probe.
static Record sel[MAX_LIGHTS];
static int selCount;
static int ms_emittersDrawn;

bool Covers(float x, float y, float z, float radius) {
  float p[3] = {x, y, z};
  float r2 = radius * radius;
  for (int i = 0; i < selCount; i++)
    if (DistSqr(sel[i].pos, p) <= r2)
      return true;
  return false;
}

const Record *Selected(int *count) {
  *count = selCount;
  return sel;
}

/*
 * A car's own lamps.
 *
 * The coronas a car registers are glows, not cones: a headlight is a spot with an
 * edge and a range, and the painted pool the engine stores for it was the
 * stand-in for exactly that. Two records per car that has its lights on - a spot
 * at the headlights, a point at the taillights - and only for the nearest few,
 * because a street full of traffic would otherwise spend the whole light budget
 * on cars.
 *
 * The positions are the model's own: CVehicleModelInfo::m_positions has the
 * headlight and taillight anchors, which is what the engine itself uses when it
 * places the coronas this replaces.
 */
static void AddCarLights(const float eye[3], Candidate *candidates, int *n,
                         int max) {
  CVehiclePool *pool = CPools::GetVehiclePool();
  if (pool == nil)
    return;

  CVehicle *player = FindPlayerVehicle();
  int added = 0;
  for (int i = 0; i < pool->GetSize() && *n < max && added < 12; i++) {
    CVehicle *v = pool->GetSlot(i);
    if (v == nil || !v->IsCar())
      continue;
    // The engine's own test for "this car has its lights on", so Coral and the
    // stock renderer agree about which cars are lit.
    if (!v->bLightsOn || !v->bEngineOn || v->GetStatus() == STATUS_WRECKED)
      continue;

    float pos[3] = {v->GetPosition().x, v->GetPosition().y, v->GetPosition().z};
    float d = DistSqr(pos, eye);
    // A headlight reaches thirty metres; past that it cannot light anything
    // this eye can see, and the slot is better spent on a nearer car.
    if (d > 45.0f * 45.0f && v != player)
      continue;

    CVehicleModelInfo *mi =
        (CVehicleModelInfo *)CModelInfo::GetModelInfo(v->GetModelIndex());
    if (mi == nil)
      continue;

    bool halogen = v->pHandling != nil && (v->pHandling->Flags & HANDLING_HALOGEN_LIGHTS) != 0;
    float warm[3] = {0.82f, 0.82f, 0.74f};
    float cool[3] = {0.72f, 0.78f, 1.0f};
    float *beam = halogen ? cool : warm;

    if (((CAutomobile*)v)->Damage.GetLightStatus(VEHLIGHT_FRONT_LEFT) != LIGHT_STATUS_OK &&
        ((CAutomobile*)v)->Damage.GetLightStatus(VEHLIGHT_FRONT_RIGHT) != LIGHT_STATUS_OK)
      continue;
    CVector head = v->GetMatrix() * mi->m_positions[CAR_POS_HEADLIGHTS];
    CVector forward = v->GetForward();
    Candidate &cand = candidates[(*n)++];
    Defaults(&cand.rec);
    cand.rec.type = TYPE_SPOT;
    cand.rec.pos[0] = head.x;
    cand.rec.pos[1] = head.y;
    cand.rec.pos[2] = head.z;
    cand.rec.dir[0] = forward.x;
    cand.rec.dir[1] = forward.y;
    cand.rec.dir[2] = forward.z;
    for (int k = 0; k < 3; k++)
      cand.rec.colour[k] = beam[k];
    // A beam, not a floodlight: thirty metres of range and a cone that is full
    // inside twelve degrees and gone by thirty-four.
    cand.rec.range = 30.0f;
    cand.rec.inner = 12.0f;
    cand.rec.outer = 34.0f;
    cand.rec.intensity = 1.4f;
    cand.dist = d;
    added++;

    // The taillights: dim red points, brighter while braking, which is what the
    // engine's own light records for them already meant.
    if (((CAutomobile*)v)->Damage.GetLightStatus(VEHLIGHT_REAR_LEFT) != LIGHT_STATUS_OK &&
        ((CAutomobile*)v)->Damage.GetLightStatus(VEHLIGHT_REAR_RIGHT) != LIGHT_STATUS_OK)
      continue;
    if (*n >= max)
      break;
    CVector tail = v->GetMatrix() * mi->m_positions[CAR_POS_TAILLIGHTS];
    Candidate &rear = candidates[(*n)++];
    Defaults(&rear.rec);
    rear.rec.type = TYPE_POINT;
    rear.rec.pos[0] = tail.x;
    rear.rec.pos[1] = tail.y;
    rear.rec.pos[2] = tail.z;
    rear.rec.colour[0] = 0.62f;
    rear.rec.colour[1] = 0.06f;
    rear.rec.colour[2] = 0.03f;
    rear.rec.range = 4.5f;
    rear.rec.intensity = v->m_fBrakePedal > 0.0f ? 1.1f : 0.55f;
    rear.dist = d;
    added++;
  }
}

// A second of truth about what the records are made of: how many came from the
// authored effects, how many from coronas, and what the two intensity sources
// read. A lamp whose record is there with intensity 0 is a lamp that lights
// nothing, and that is invisible in a picture of the frame.
static void LogRecordSources(int effects, int coronas,
                             CRegisteredCorona *const *list) {
  static uint32 last;
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (now - last < 1000)
    return;
  last = now;
  int alpha = -1, fade = -1;
  if (coronas > 0 && list[0] != nil) {
    alpha = list[0]->alpha;
    fade = list[0]->fadeAlpha;
  }
  LOGD(LOGCAT_RENDERER,
       "coral lights: %d effect records, %d coronas (first alpha %d fade %d), "
       "sprite brightness %.1f, %d emitters drawn\n",
       effects, coronas, alpha, fade, CTimeCycle::GetSpriteBrightness(),
       ms_emittersDrawn);
}

void Select(const float eye[3], float (*out)[16], int *count, int max) {
  static Candidate candidates[MAX_CANDIDATES];
  int n = 0;

  // The frame's budget, which the A/B and the 8/16 cost curve move at runtime.
  if (max > MaxLights)
    max = MaxLights;
  if (max < 0)
    max = 0;
  if (max == 0) {
    selCount = 0;
    *count = 0;
    return;
  }

  // Authored lights first: they are the only light a room has, so they win a
  // slot over a street lamp. A directional one is global and always included.
  for (int i = 0; i < numAuthored && n < MAX_CANDIDATES; i++) {
    Record *r = &authored[i];
    float d = r->type == TYPE_DIRECTIONAL ? 0.0f : DistSqr(r->pos, eye);
    if (r->type != TYPE_DIRECTIONAL && d > 250.0f * 250.0f)
      continue;
    candidates[n].rec = *r;
    candidates[n].dist = d;
    n++;
  }

  // The 2dfx lamps first: they are the authored records, they carry the radius,
  // and they are what a lamp is lit by now that its sprite and its pool are gone.
  for (int i = 0; i < numEffectLights && n < MAX_CANDIDATES; i++) {
    Record *r = &effectLights[i];
    float d = DistSqr(r->pos, eye);
    if (d > 60.0f * 60.0f)
      continue;
    candidates[n].rec = *r;
    candidates[n].dist = d;
    n++;
  }
  // Consumed: the list is refilled by this frame's entity registration.
  numEffectLights = 0;

  // Then the map's 2dfx lights, as the engine registered them this frame. Their
  // pool is already culled and distance-limited, so this is a short walk.
  CRegisteredCorona *coronas[64];
  int numCoronas = CCoronas::GetActiveCoronas(coronas, 64);
  LogRecordSources(n, numCoronas, coronas);
  for (int i = 0; i < numCoronas && n < MAX_CANDIDATES; i++) {
    CRegisteredCorona *c = coronas[i];
    if (c == nil)
      continue;
    float pos[3] = {c->coors.x, c->coors.y, c->coors.z};
    float d = DistSqr(pos, eye);
    if (d > 60.0f * 60.0f)
      continue;
    // A corona that an effect record already describes is the same lamp twice.
    bool covered = false;
    for (int k = 0; k < n && !covered; k++)
      if (candidates[k].rec.type != TYPE_DIRECTIONAL &&
          DistSqr(candidates[k].rec.pos, pos) < 1.0f)
        covered = true;
    if (covered)
      continue;
    Candidate &cand = candidates[n++];
    Defaults(&cand.rec);
    cand.rec.type = TYPE_POINT;
    for (int k = 0; k < 3; k++)
      cand.rec.pos[k] = pos[k];
    cand.rec.colour[0] = c->red / 255.0f;
    cand.rec.colour[1] = c->green / 255.0f;
    cand.rec.colour[2] = c->blue / 255.0f;
    // The sprite's size is how big the glow looks; the light it stands for
    // reaches further, and is clamped to something street-sized.
    cand.rec.range = Clamp(c->size * 6.0f, 5.0f, 30.0f);
    // A corona that is fading or off screen contributes less, which keeps a
    // light behind the camera from lighting the wall in front of it.
    //
    // The fade is not part of this: fadeAlpha is the registration fade-in and it
    // is zero on the frame a corona is (re)made, so using it made every
    // corona-derived light dark for its whole life.
    cand.rec.intensity = c->alpha / 255.0f;
    cand.dist = d;
  }

  AddCarLights(eye, candidates, &n, MAX_CANDIDATES);

  // Nearest first, and only the first `max` get a slot. Selection sort stops
  // after `max`, which is all this needs.
  int take = n < max ? n : max;
  for (int slot = 0; slot < take; slot++) {
    int best = slot;
    for (int i = slot + 1; i < n; i++)
      if (candidates[i].dist < candidates[best].dist)
        best = i;
    if (best != slot) {
      Candidate tmp = candidates[slot];
      candidates[slot] = candidates[best];
      candidates[best] = tmp;
    }
  }

  float *dst = &out[0][0];
  for (int i = 0; i < take; i++) {
    Record *r = &candidates[i].rec;
    sel[i] = *r;
    float range = r->range > 0.01f ? r->range : 0.01f;
    float inner = cosf(r->inner * 3.14159265f / 180.0f);
    float outer = cosf(r->outer * 3.14159265f / 180.0f);
    if (inner <= outer)
      inner = outer + 0.001f;
    dst[i * 16 + 0] = r->pos[0];
    dst[i * 16 + 1] = r->pos[1];
    dst[i * 16 + 2] = r->pos[2];
    dst[i * 16 + 3] = 1.0f / (range * range);
    dst[i * 16 + 4] = r->colour[0];
    dst[i * 16 + 5] = r->colour[1];
    dst[i * 16 + 6] = r->colour[2];
    dst[i * 16 + 7] = r->intensity;
    dst[i * 16 + 8] = r->dir[0];
    dst[i * 16 + 9] = r->dir[1];
    dst[i * 16 + 10] = r->dir[2];
    dst[i * 16 + 11] = outer;
    dst[i * 16 + 12] = (float)r->type;
    dst[i * 16 + 13] = 1.0f / (inner - outer);
    dst[i * 16 + 14] = 0.0f;
    dst[i * 16 + 15] = 0.0f;
  }
  for (int i = take; i < max; i++)
    for (int k = 0; k < 16; k++)
      dst[i * 16 + k] = 0.0f;
  selCount = take;
  *count = take;
}

/*
 * The emitter, as real geometry.
 *
 * A lamp with a record needs a *visible* emitter: the corona was the only thing
 * that said "a light is here", and Coral replaced its light with one the frame can
 * measure but nobody can see. The obvious fix - an emissive material on the lamp
 * head - cannot be made: lamppost3 has one material for the whole post and the
 * pole samples the entire texture, so no mask separates the two.
 *
 * So the emitter is a body at the record's own position: an octahedron, six
 * vertices and eight triangles, drawn unlit at the record's colour times
 * EmitterStrength. It is not a billboard - it is geometry at the light's place,
 * so it has depth and a silhouette, it hides behind a wall the light is behind,
 * and it exists exactly where a record exists: an authored light in a dark room
 * gets a bulb for free, and a lamp with no record does not glow.
 *
 * Size: it keeps a roughly constant screen size, radius = 0.8 % of the distance,
 * clamped to 5 cm .. 40 cm. Constant screen size is the choice worth naming: a
 * fixed 10 cm body is one pixel at 40 m, and a body that grows without a clamp is
 * a blob in the player's face. At the acceptance camera (a lamp 25 m away) that is
 * a 20 cm globe, about fifteen pixels across before the bloom.
 *
 * Brightness above 1.0 comes from drawing the batch more than once with additive
 * blending: Im3D carries vertex colours as bytes, so one draw cannot exceed white,
 * and four passes of a quarter-strength colour add up to the strength exactly.
 */
#if defined(RW_D3D9) || defined(RW_D3D12)
void RenderEmitters(void) {
  if (!Coral::WantsWorld() || EmitterStrength <= 0.0f || selCount == 0)
    return;
  if (rw::engine == nil || rw::engine->currentCamera == nil)
    return;
  rw::V3d eye = rw::engine->currentCamera->getFrame()->getLTM()->pos;

  // Eight triangles per light, six distinct corners.
  static const int32 FACES[24] = {4, 0, 2, 4, 2, 1, 4, 1, 3, 4, 3, 0,
                                  5, 2, 0, 5, 1, 2, 5, 3, 1, 5, 0, 3};
  static RwIm3DVertex verts[MAX_LIGHTS * 24];
  static uint16 indices[MAX_LIGHTS * 24];
  static bool indicesReady;
  if (!indicesReady) {
    for (int32 i = 0; i < MAX_LIGHTS * 24; i++)
      indices[i] = (uint16)i;
    indicesReady = true;
  }

  // The number of additive passes: the cheapest way to put a colour above 1.0
  // through a stage that carries bytes. Eight passes with the default strength of
  // six is a peak of six, which is the headroom the bloom needs to grow a visible
  // halo rather than a hard-edged disc.
  const int32 passes = 8;
  int32 n = 0;
  int32 lightsDrawn = 0;
  {
    // Once a second, why the frame has as many emitters as it has: a lamp that is
    // selected and does not glow has to be answered with a number, not a guess.
    static uint32 lastLog;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - lastLog >= 1000) {
      lastLog = now;
      LOGD(LOGCAT_RENDERER,
           "coral emitters: strength %.2f, %d records selected, wants %d\n",
           EmitterStrength, selCount, Coral::WantsWorld() ? 1 : 0);
    }
  }
  for (int32 i = 0; i < selCount && lightsDrawn < MAX_LIGHTS; i++) {
    const Record *r = &sel[i];
    if (r->type != TYPE_POINT && r->type != TYPE_SPOT)
      continue;
    float dx = r->pos[0] - eye.x, dy = r->pos[1] - eye.y,
          dz = r->pos[2] - eye.z;
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (d > 320.0f)
      continue;
    float radius = Clamp(d * 0.008f, 0.05f, 0.4f);
    // What one pass contributes: the record's colour and intensity, scaled so
    // `passes` of them land on EmitterStrength.
    float gain = EmitterStrength * r->intensity / (float)passes;
    uint8 cr = (uint8)Clamp(r->colour[0] * gain * 255.0f, 0.0f, 255.0f);
    uint8 cg = (uint8)Clamp(r->colour[1] * gain * 255.0f, 0.0f, 255.0f);
    uint8 cb = (uint8)Clamp(r->colour[2] * gain * 255.0f, 0.0f, 255.0f);
    if (cr == 0 && cg == 0 && cb == 0)
      continue;

    rw::V3d corner[6] = {{r->pos[0], r->pos[1], r->pos[2] + radius},
                         {r->pos[0] + radius, r->pos[1], r->pos[2]},
                         {r->pos[0], r->pos[1] + radius, r->pos[2]},
                         {r->pos[0] - radius, r->pos[1], r->pos[2]},
                         {r->pos[0], r->pos[1] - radius, r->pos[2]},
                         {r->pos[0], r->pos[1], r->pos[2] - radius}};
    for (int32 f = 0; f < 24; f++) {
      const rw::V3d &p = corner[FACES[f]];
      RwIm3DVertexSetPos(&verts[n], p.x, p.y, p.z);
      RwIm3DVertexSetRGBA(&verts[n], cr, cg, cb, 255);
      n++;
    }
    lightsDrawn++;
  }
  if (n == 0)
    return;

  // The frame's state is put back: this runs inside the scene, and a lamp must
  // not decide the blend state of everything drawn after it.
  uint32 zTest, zWrite, fog, cull, src, dest, alpha;
  RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &zTest);
  RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &zWrite);
  RwRenderStateGet(rwRENDERSTATEFOGENABLE, &fog);
  RwRenderStateGet(rwRENDERSTATECULLMODE, &cull);
  RwRenderStateGet(rwRENDERSTATESRCBLEND, &src);
  RwRenderStateGet(rwRENDERSTATEDESTBLEND, &dest);
  RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &alpha);

  // Depth test on so a lamp behind a wall does not shine through it, depth write
  // off so the emitter does not occlude what is behind it.
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);
#ifdef RW_D3D9
  if (rw::d3d::d3ddevice != nil)
    rw::d3d::d3ddevice->SetRenderState(D3DRS_DITHERENABLE, FALSE);
#endif

  for (int32 pass = 0; pass < passes; pass++)
    if (RwIm3DTransform(verts, n, nil,
                        rwIM3D_VERTEXXYZ | rwIM3D_VERTEXRGBA) != nil) {
      RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, indices, n);
      RwIm3DEnd();
    }
  ms_emittersDrawn = lightsDrawn;

  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)(uintptr)zTest);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)(uintptr)zWrite);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)(uintptr)fog);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)(uintptr)cull);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)(uintptr)alpha);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)(uintptr)src);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)(uintptr)dest);
}
#else
void RenderEmitters(void) {}
#endif

int EmittersDrawn(void) { return ms_emittersDrawn; }

} // namespace CoralLights

#endif
