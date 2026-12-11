// CoralShadow: sampling the sun shadow map that renderer/CoralShadow.cpp
// builds.
//
// The map is light-space depth packed into a colour raster, because RenderWare
// has no depth raster a shader can read on both backends: red is the high byte
// of the depth and green the low one, 65536 steps over coralShadowDepthRange.y
// metres. Sampling is nearest on purpose: a filtered tap would average two
// depths into a third that belongs to neither, so the PCF is taken here, with
// nine taps, and the texture must stay point sampled.
//
// The uniforms are the Constants struct CoralShadow::ShaderConstants()
// publishes. They are declared here so the snippet can be included and used as
// it is; a pipeline that allocates its own registers defines
// CORALSHADOW_UNIFORMS first and declares them itself (GLSL always does, since
// GL locates uniforms by name).
//
//   coralShadowRow0..2     rows 0..2 of worldToShadow: (u, v, depth) of a world
//                          position, taken as the dot product with (x, y, z, 1)
//   coralShadowMap         the depth raster, point sampled, clamped
//   coralShadowDirection   xyz: the direction the sun travels, w: strength 0..1
//   coralShadowTexel       xy: 1 / resolution, w: 1 when the map is this
//                          frame's (0 when the pass did not run)
//   coralShadowDepthRange  y: the metres of light-axis depth a stored depth of
//                          1 covers (x is 0, the light camera's eye)
//   coralShadowBias        x: constant metres, y: slope-scaled metres
//
// CoralShadow::BindForShading() is the moment they describe the frame's map;
// CoralShadow::DepthTexture() is the texture to bind.

#ifdef CORALSHADOW_GLSL

uniform sampler2D coralShadowMap;
uniform vec4 coralShadowRow0;
uniform vec4 coralShadowRow1;
uniform vec4 coralShadowRow2;
uniform vec4 coralShadowDirection;
uniform vec4 coralShadowTexel;
uniform vec4 coralShadowDepthRange;
uniform vec4 coralShadowBias;

// A world position's texture coordinate and its depth in the map, both in
// [0,1]. Outside that box the map says nothing about the point.
vec3 CoralShadowCoord(vec3 worldPos) {
  vec4 p = vec4(worldPos, 1.0);
  return vec3(dot(coralShadowRow0, p), dot(coralShadowRow1, p),
              dot(coralShadowRow2, p));
}

float CoralShadowDepth(vec2 uv) {
  vec4 texel = texture(coralShadowMap, uv);
  return (texel.r * 65280.0 + texel.g * 255.0) / 65535.0;
}

// 0 is fully shadowed, 1 fully lit. `normal` is the receiver's world normal:
// the bias grows as the sun grazes the surface.
float CoralShadowFactor(vec3 worldPos, vec3 normal) {
  if (coralShadowTexel.w < 0.5)
    return 1.0; // no map for this frame
  // One and a half texels along the normal: the grazing-angle acne cure that
  // costs nothing and does not widen the penumbra like extra depth bias does.
  float texelWorld = coralShadowTexel.x * coralShadowDepthRange.z;
  vec3 sc = CoralShadowCoord(worldPos + normal * (texelWorld * 1.5));
  if (any(lessThan(sc, vec3(0.0))) || any(greaterThan(sc, vec3(1.0))))
    return 1.0;

  float cosSun = clamp(dot(normal, -coralShadowDirection.xyz), 0.0, 1.0);
  float bias = (coralShadowBias.x + coralShadowBias.y * (1.0 - cosSun)) /
               coralShadowDepthRange.y;
  float depth = sc.z - bias;

  // A rotated ring rather than a 3x3 box: the box's taps land on the texel grid
  // and read as stairs, a ring turned per pixel by a hash of the coordinate
  // breaks the grid into a gradient. 12 taps, one and a half texels out, so the
  // penumbra is ~3 texels like the box was but without the alignment.
  float ang = fract(sin(dot(sc.xy, vec2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
  float lit = 0.0;
  for (int i = 0; i < 12; i++) {
    float a = (float(i) / 12.0) * 6.2831853 + ang;
    vec2 d = vec2(cos(a), sin(a)) * 1.5;
    lit += depth > CoralShadowDepth(sc.xy + d * coralShadowTexel.xy) ? 0.0 : 1.0;
  }
  lit /= 12.0;


  // The hour's own strength: the shadow at dusk is not the shadow at noon.
  return mix(1.0, lit, coralShadowDirection.w);
}

#else // HLSL

#ifndef CORALSHADOW_UNIFORMS
#define CORALSHADOW_UNIFORMS
sampler2D coralShadowMap : register(s7);
float4 coralShadowRow0 : register(c24);
float4 coralShadowRow1 : register(c25);
float4 coralShadowRow2 : register(c26);
float4 coralShadowDirection : register(c27);
float4 coralShadowTexel : register(c28);
float4 coralShadowDepthRange : register(c29);
float4 coralShadowBias : register(c30);
#endif

// A world position's texture coordinate and its depth in the map, both in
// [0,1]. Outside that box the map says nothing about the point.
float3 CoralShadowCoord(float3 worldPos) {
  float4 p = float4(worldPos, 1.0);
  return float3(dot(coralShadowRow0, p), dot(coralShadowRow1, p),
                dot(coralShadowRow2, p));
}

float CoralShadowDepth(float2 uv) {
  float4 texel = tex2D(coralShadowMap, uv);
  return (texel.r * 65280.0 + texel.g * 255.0) / 65535.0;
}

// 0 is fully shadowed, 1 fully lit. `normal` is the receiver's world normal:
// the bias grows as the sun grazes the surface.
float CoralShadowFactor(float3 worldPos, float3 normal) {
  if (coralShadowTexel.w < 0.5)
    return 1.0; // no map for this frame
  // One and a half texels along the normal: the grazing-angle acne cure that
  // costs nothing and does not widen the penumbra like extra depth bias does.
  float texelWorld = coralShadowTexel.x * coralShadowDepthRange.z;
  float3 sc = CoralShadowCoord(worldPos + normal * (texelWorld * 1.5));
  if (any(sc < 0.0) || any(sc > 1.0))
    return 1.0;

  float cosSun = saturate(dot(normal, -coralShadowDirection.xyz));
  float bias = (coralShadowBias.x + coralShadowBias.y * (1.0 - cosSun)) /
               coralShadowDepthRange.y;
  float depth = sc.z - bias;

  // A rotated ring rather than a 3x3 box: the box's taps land on the texel grid
  // and read as stairs, a ring turned per pixel by a hash of the coordinate
  // breaks the grid into a gradient. 12 taps, one and a half texels out, so the
  // penumbra is ~3 texels like the box was but without the alignment.
  float ang = frac(sin(dot(sc.xy, float2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
  float lit = 0.0;
  [unroll] for (int i = 0; i < 12; i++) {
    float a = (float(i) / 12.0) * 6.2831853 + ang;
    float2 d = float2(cos(a), sin(a)) * 1.5;
    lit += depth > CoralShadowDepth(sc.xy + d * coralShadowTexel.xy) ? 0.0 : 1.0;
  }
  lit /= 12.0;

  // The hour's own strength: the shadow at dusk is not the shadow at noon.
  return lerp(1.0, lit, coralShadowDirection.w);
}

#endif
