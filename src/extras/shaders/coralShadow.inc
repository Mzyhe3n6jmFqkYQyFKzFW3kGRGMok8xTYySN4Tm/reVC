// CoralShadow: sampling the sun shadow maps that renderer/CoralShadow.cpp
// builds.
//
// There are two, and they answer two different questions:
//
//   coralShadow*   the far map: everything that does not move - buildings,
//                  trees, props - over a wide area, rebuilt only when the light
//                  or the camera's texel changes. It is what makes the street
//                  dark on one side.
//   coralNear*     the near map: what moves - vehicles - over a small area,
//                  cleared and drawn every frame, so a car's shadow is where
//                  the car is. Twice the texels per metre of the far map.
//
// A receiver takes the darker of the two.
//
// Both are light-space depth in a colour raster, because RenderWare has no
// depth raster a shader can read on both backends: red is the high byte of the
// depth and green the low one, 65536 steps over the map's depthRange.y metres.
// Sampling is nearest on purpose: a filtered tap would average two depths into
// a third that belongs to neither, so the PCF is taken here, with twelve taps,
// and the textures must stay point sampled.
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
//   coralShadowBias        x: constant metres, y: the world size of one texel -
//                          divided by the receiver's N.L in the shader, which is
//                          the depth its own surface spans across that texel
//
// coralNearRow0..2, coralNearTexel, coralNearDepthRange and coralNearBias are
// the near map's copies of the same records.
//
// CoralShadow::BindForShading() is the moment they describe the frame's maps;
// CoralShadow::DepthTexture() and CoralShadow::NearDepthTexture() are the
// textures to bind.

#ifdef CORALSHADOW_GLSL

uniform sampler2D coralShadowMap;
uniform vec4 coralShadowRow0;
uniform vec4 coralShadowRow1;
uniform vec4 coralShadowRow2;
uniform vec4 coralShadowDirection;
uniform vec4 coralShadowTexel;
uniform vec4 coralShadowDepthRange;
uniform vec4 coralShadowBias;

uniform sampler2D coralNearMap;
uniform vec4 coralNearRow0;
uniform vec4 coralNearRow1;
uniform vec4 coralNearRow2;
uniform vec4 coralNearTexel;
uniform vec4 coralNearDepthRange;
uniform vec4 coralNearBias;

// A world position's texture coordinate and its depth in a map, both in [0,1].
// Outside that box the map says nothing about the point.
vec3 CoralShadowCoordOf(vec4 row0, vec4 row1, vec4 row2, vec3 worldPos) {
  vec4 p = vec4(worldPos, 1.0);
  return vec3(dot(row0, p), dot(row1, p), dot(row2, p));
}

float CoralShadowDepth(sampler2D map, vec2 uv) {
  vec4 texel = texture(map, uv);
  return (texel.r * 65280.0 + texel.g * 255.0) / 65535.0;
}

// The PCF both maps share: five taps in a rotated pentagon, see the HLSL half.
float CoralShadowRing(sampler2D map, vec2 uv, vec2 texel, float depth) {
  float ang = fract(sin(dot(uv, vec2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
  float sa = sin(ang);
  float ca = cos(ang);
  vec2 r0 = vec2(ca, sa) * 1.5;
  vec2 r1 = vec2(ca * 0.30901699 - sa * 0.95105652,
                 sa * 0.30901699 + ca * 0.95105652) * 1.5;
  vec2 r2 = vec2(ca * -0.80901699 - sa * 0.58778525,
                 sa * -0.80901699 + ca * 0.58778525) * 1.5;
  vec2 r3 = vec2(ca * -0.80901699 - sa * -0.58778525,
                 sa * -0.80901699 + ca * -0.58778525) * 1.5;
  vec2 r4 = vec2(ca * 0.30901699 - sa * -0.95105652,
                 sa * 0.30901699 + ca * -0.95105652) * 1.5;
  float lit = 0.0;
  lit += depth > CoralShadowDepth(map, uv + r0 * texel) ? 0.0 : 1.0;
  lit += depth > CoralShadowDepth(map, uv + r1 * texel) ? 0.0 : 1.0;
  lit += depth > CoralShadowDepth(map, uv + r2 * texel) ? 0.0 : 1.0;
  lit += depth > CoralShadowDepth(map, uv + r3 * texel) ? 0.0 : 1.0;
  lit += depth > CoralShadowDepth(map, uv + r4 * texel) ? 0.0 : 1.0;
  return lit * 0.2;
}

// 0 is fully shadowed, 1 fully lit. `normal` is the receiver's world normal:
// the bias grows as the sun grazes the surface.
float CoralShadowFactorFar(vec3 worldPos, vec3 normal) {
  if (coralShadowTexel.w < 0.5)
    return 1.0; // no map for this frame
  // One and a half texels along the normal: the grazing-angle acne cure that
  // costs nothing and does not widen the penumbra like extra depth bias does.
  float texelWorld = coralShadowTexel.x * coralShadowDepthRange.z;
  vec3 sc = CoralShadowCoordOf(coralShadowRow0, coralShadowRow1, coralShadowRow2,
                               worldPos + normal * (texelWorld * 1.5));
  if (any(lessThan(sc, vec3(0.0))) || any(greaterThan(sc, vec3(1.0))))
    return 1.0;

  // A texel covers texelWorld / cosSun metres along a surface tilted away from
  // the light, and the depth spans that many metres across it, so this is what
  // the receiver's own depth gradient needs. A wall nearly parallel to the light
  // is the case that matters: its texel is stretched tens of times along the
  // wall, and a fixed couple of texels of bias cannot cover it, which is the
  // striped acne a low camera sees down a facade. Floored, because a surface
  // edge-on to the light would ask for an unbounded offset (and is lit by the sky
  // alone in any case).
  float cosSun = clamp(dot(normal, -coralShadowDirection.xyz), 0.0, 1.0);
  float bias = (coralShadowBias.x + coralShadowBias.y / max(cosSun, 0.1)) /
               coralShadowDepthRange.y;

  // The hour's own strength: the shadow at dusk is not the shadow at noon.
  return mix(1.0, CoralShadowRing(coralShadowMap, sc.xy, coralShadowTexel.xy,
                                  sc.z - bias),
             coralShadowDirection.w);
}

float CoralShadowFactorNear(vec3 worldPos, vec3 normal) {
  if (coralNearTexel.w < 0.5)
    return 1.0;
  float texelWorld = coralNearTexel.x * coralNearDepthRange.z;
  vec3 sc = CoralShadowCoordOf(coralNearRow0, coralNearRow1, coralNearRow2,
                               worldPos + normal * (texelWorld * 1.5));
  if (any(lessThan(sc, vec3(0.0))) || any(greaterThan(sc, vec3(1.0))))
    return 1.0;

  float cosSun = clamp(dot(normal, -coralShadowDirection.xyz), 0.0, 1.0);
  float bias = (coralNearBias.x + coralNearBias.y / max(cosSun, 0.1)) /
               coralNearDepthRange.y;

  return mix(1.0, CoralShadowRing(coralNearMap, sc.xy, coralNearTexel.xy,
                                  sc.z - bias),
             coralShadowDirection.w);
}

// Both maps are depth maps of the same sun, so the nearer caster is the one
// that blocks it: the receiver takes the darker answer. The near map decides
// inside its box (a car's shadow follows the car), the far map everywhere else.
float CoralShadowFactor(vec3 worldPos, vec3 normal) {
  return min(CoralShadowFactorFar(worldPos, normal),
             CoralShadowFactorNear(worldPos, normal));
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

sampler2D coralNearMap : register(s6);
float4 coralNearRow0 : register(c31);
float4 coralNearRow1 : register(c32);
float4 coralNearRow2 : register(c33);
float4 coralNearTexel : register(c34);
float4 coralNearDepthRange : register(c35);
float4 coralNearBias : register(c36);
#endif

// A world position's texture coordinate and its depth in a map, both in [0,1].
float3 CoralShadowCoordOf(float4 row0, float4 row1, float4 row2,
                          float3 worldPos) {
  float4 p = float4(worldPos, 1.0);
  return float3(dot(row0, p), dot(row1, p), dot(row2, p));
}

float CoralShadowDepth(sampler2D map, float2 uv) {
  float4 texel = tex2D(map, uv);
  return (texel.r * 65280.0 + texel.g * 255.0) / 65535.0;
}

// The PCF both maps share.
//
// Five taps in a pentagon one and a half texels out, turned per pixel by a hash
// of the coordinate: the box's taps land on the texel grid and read as stairs, a
// turned ring breaks the grid into a gradient. The radius is what sets the
// penumbra width - three texels, as the old twelve-tap ring had - and the tap
// count only decides how smooth the gradient across it is.
//
// Two things here are about the shader budget on purpose. The five directions are
// constants rotated by a single per-pixel angle, so a pixel costs one sine and
// one cosine instead of a pair for every tap, and five fetches instead of twelve.
// With two maps that is ten fetches in total instead of twenty-four, and the
// ps_3_0 temporary file was full to r31 before this.
float CoralShadowRing(sampler2D map, float2 uv, float2 texel, float depth) {
  float ang = frac(sin(dot(uv, float2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
  float sa, ca;
  sincos(ang, sa, ca);
  // cos/sin of 0, 72, 144, 216 and 288 degrees, turned by the pixel's angle and
  // scaled to the ring's radius in texels.
  float2 r0 = float2(ca, sa) * 1.5;
  float2 r1 = float2(ca * 0.30901699 - sa * 0.95105652,
                     sa * 0.30901699 + ca * 0.95105652) * 1.5;
  float2 r2 = float2(ca * -0.80901699 - sa * 0.58778525,
                     sa * -0.80901699 + ca * 0.58778525) * 1.5;
  float2 r3 = float2(ca * -0.80901699 - sa * -0.58778525,
                     sa * -0.80901699 + ca * -0.58778525) * 1.5;
  float2 r4 = float2(ca * 0.30901699 - sa * -0.95105652,
                     sa * 0.30901699 + ca * -0.95105652) * 1.5;

  float lit = 0.0;
  lit += depth > CoralShadowDepth(map, uv + r0 * texel) ? 0.0 : 1.0;
  lit += depth > CoralShadowDepth(map, uv + r1 * texel) ? 0.0 : 1.0;
  lit += depth > CoralShadowDepth(map, uv + r2 * texel) ? 0.0 : 1.0;
  lit += depth > CoralShadowDepth(map, uv + r3 * texel) ? 0.0 : 1.0;
  lit += depth > CoralShadowDepth(map, uv + r4 * texel) ? 0.0 : 1.0;
  return lit * 0.2;
}

// 0 is fully shadowed, 1 fully lit. `normal` is the receiver's world normal:
// the bias grows as the sun grazes the surface.
float CoralShadowFactorFar(float3 worldPos, float3 normal) {
  if (coralShadowTexel.w < 0.5)
    return 1.0; // no map for this frame
  // One and a half texels along the normal: the grazing-angle acne cure that
  // costs nothing and does not widen the penumbra like extra depth bias does.
  float texelWorld = coralShadowTexel.x * coralShadowDepthRange.z;
  float3 sc = CoralShadowCoordOf(coralShadowRow0, coralShadowRow1,
                                 coralShadowRow2,
                                 worldPos + normal * (texelWorld * 1.5));
  if (any(sc < 0.0) || any(sc > 1.0))
    return 1.0;

  float cosSun = saturate(dot(normal, -coralShadowDirection.xyz));
  float bias = (coralShadowBias.x + coralShadowBias.y / max(cosSun, 0.1)) /
               coralShadowDepthRange.y;

  // The hour's own strength: the shadow at dusk is not the shadow at noon.
  return lerp(1.0, CoralShadowRing(coralShadowMap, sc.xy, coralShadowTexel.xy,
                                   sc.z - bias),
              coralShadowDirection.w);
}

float CoralShadowFactorNear(float3 worldPos, float3 normal) {
  if (coralNearTexel.w < 0.5)
    return 1.0;
  float texelWorld = coralNearTexel.x * coralNearDepthRange.z;
  float3 sc = CoralShadowCoordOf(coralNearRow0, coralNearRow1, coralNearRow2,
                                 worldPos + normal * (texelWorld * 1.5));
  if (any(sc < 0.0) || any(sc > 1.0))
    return 1.0;

  float cosSun = saturate(dot(normal, -coralShadowDirection.xyz));
  float bias = (coralNearBias.x + coralNearBias.y / max(cosSun, 0.1)) /
               coralNearDepthRange.y;

  return lerp(1.0, CoralShadowRing(coralNearMap, sc.xy, coralNearTexel.xy,
                                   sc.z - bias),
              coralShadowDirection.w);
}

// Both maps are depth maps of the same sun, so the nearer caster is the one
// that blocks it: the receiver takes the darker answer.
float CoralShadowFactor(float3 worldPos, float3 normal) {
  return min(CoralShadowFactorFar(worldPos, normal),
             CoralShadowFactorNear(worldPos, normal));
}

#endif
