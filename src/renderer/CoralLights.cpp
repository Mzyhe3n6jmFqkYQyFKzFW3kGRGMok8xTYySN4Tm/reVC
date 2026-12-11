#include "common.h"
#include "crossplatform.h"

#ifdef EXTENDED_PIPELINES

#include "Coronas.h"
#include "FileMgr.h"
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

void Select(const float eye[3], float (*out)[16], int *count, int max) {
  static Candidate candidates[MAX_CANDIDATES];
  int n = 0;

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

  // Then the map's 2dfx lights, as the engine registered them this frame. Their
  // pool is already culled and distance-limited, so this is a short walk.
  CRegisteredCorona *coronas[64];
  int numCoronas = CCoronas::GetActiveCoronas(coronas, 64);
  for (int i = 0; i < numCoronas && n < MAX_CANDIDATES; i++) {
    CRegisteredCorona *c = coronas[i];
    if (c == nil)
      continue;
    float pos[3] = {c->coors.x, c->coors.y, c->coors.z};
    float d = DistSqr(pos, eye);
    if (d > 60.0f * 60.0f)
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
    cand.rec.intensity = (c->alpha / 255.0f) * (c->fadeAlpha / 255.0f);
    cand.dist = d;
  }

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
  *count = take;
}

} // namespace CoralLights

#endif
