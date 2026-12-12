#ifndef __GTA_CORALLIGHTS_H__
#define __GTA_CORALLIGHTS_H__

#ifdef EXTENDED_PIPELINES

/*
 * Coral's lights.
 *
 * With Coral on, a surface is as bright as the lights that reach it and nothing
 * else, so this is the whole light model: the sun (Coral::UpdateLighting), the
 * sky as ambient, and the records here. A room with no record in
 * data/lights.toml is black, which is the intended behaviour rather than a bug.
 *
 * Two sources feed it:
 *   - the map's 2dfx lights, which the engine already registers as coronas and
 *     which are read back through CCoronas::GetActiveCoronas;
 *   - data/lights.toml, one [[light]] table per hand-placed light, so a level
 *     author can put a lamp in a room without touching the map.
 */
namespace CoralLights {

enum { TYPE_POINT, TYPE_SPOT, TYPE_DIRECTIONAL };

// How many lights reach the shader at once. Sixteen is what the pixel shader
// constants allow; a frame with more is thinned by distance.
enum { MAX_LIGHTS = 16 };

struct Record {
  float pos[3];
  float colour[3]; // linear, 0..1
  float range;     // metres, point and spot
  float intensity; // multiplier, 1 is "as authored"
  float dir[3];    // the direction the light travels, spot and directional
  float inner;     // spot cone, degrees from the axis, full strength inside
  float outer;     // spot cone, degrees from the axis, zero outside
  int type;
};

// Reads data/lights.toml once. A missing file is not an error: the map's 2dfx
// lights still work and a room stays dark until a record is added.
void Init(void);

/*
 * One 2dfx light record, as the entity that carries it registers it.
 *
 * The effect is the only place the *range* lives: the corona it also registers
 * carries the sprite's size and the draw distance, not the radius of the light,
 * and a record built from the sprite lit five metres of nothing while the lamp
 * stood eight metres up. This is called from the same branch that registers the
 * corona, so the two describe the same lamp; Select consumes the list on the
 * next frame, which for a street lamp is not a visible delay.
 */
void AddEffectLight(const float pos[3], const float colour[3], float range,
                    float intensity);

// The lights that reach this frame: everything authored in the file within
// reach of the eye, then the nearest of the map's 2dfx lights while a slot is
// left, then the lamps of the nearest cars. Fills `out` with four float4 per
// light (position and 1/range^2, colour and intensity, direction and cos(outer),
// type and the inner/outer slope) and writes the count.
void Select(const float eye[3], float (*out)[16], int *count, int max);

/*
 * True when a record selected for this frame is at this point: the lamp is lit by
 * the light list, so the stand-in that used to say "there is a light here" - the
 * fog sprite, the corona - has nothing left to say and is not drawn.
 *
 * It answers about this frame's *selection*, so a lamp beyond the light budget
 * keeps its sprite: something has to show where the light is when its record did
 * not fit.
 */
bool Covers(float x, float y, float z, float radius);

// The records this frame's selection kept, for the probe: position, colour, range
// and intensity as the shader receives them.
const Record *Selected(int *count);

// How many of the sixteen slots this frame may use. 0 is "lamps off", which is
// the A/B: the sun, the sky and the emissive surfaces are unchanged, so a frame
// with it at 0 differs by the lamps and nothing else.
extern int32 MaxLights;

// The small emissive body drawn at each selected light, and how bright it is
// before the frame's exposure. 0 draws nothing, which is the other half of the
// emitter pair: the glow is then the only difference between two frames.
extern float EmitterStrength;
void RenderEmitters(void);
int EmittersDrawn(void);

// How many authored records were read, for the log line.
int AuthoredCount(void);

} // namespace CoralLights

#endif // EXTENDED_PIPELINES

#endif // __GTA_CORALLIGHTS_H__
