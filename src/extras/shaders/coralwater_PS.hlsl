// Coral water, pixel stage.
//
// Constants c0 (the frame's fog colour) is librw's; from c20 up the CoralWater
// module uploads once a frame. Everything that lights the surface comes from
// the current hour and weather (CTimeCycle), so the sea darkens with the sky
// instead of keeping a constant glow.
//
// The two samplers are procedural normal maps generated at init: their xy hold
// a slope, their z holds 1, so adding them tilts the up vector the way a wave
// train would.

sampler2D waveA : register(s0);
sampler2D waveB : register(s1);

float4 fogColor : register(c0);

float4 u_eye : register(c20);     // xyz camera position
float4 u_skyTop : register(c21);  // rgb colour at the zenith
float4 u_skyHor : register(c22);  // rgb colour at the horizon
float4 u_sun : register(c23);     // xyz direction to the sun, w how far above it
float4 u_sunCol : register(c24);  // rgb the sun's colour, w specular strength
float4 u_scroll : register(c25);  // xy offset of A, zw offset of B
float4 u_wave : register(c26);    // x slope, y foam, z specular power, w depth scale
float4 u_surface : register(c27); // x foam radius, y reflection, z wave fade distance
float4 u_foamCol : register(c28); // rgb colour of the foam
float4 u_shallow : register(c29); // rgb light a shallow bottom gives back

struct VS_out {
  float4 pos : POSITION;
  float4 color : COLOR0;
  float4 uv : TEXCOORD0;
  float4 wpos : TEXCOORD1;
  float4 params : TEXCOORD2;
};

float4 main(in VS_out input) : COLOR {
  float3 toEye = u_eye.xyz - input.wpos.xyz;
  float distSqr = dot(toEye, toEye);
  float3 V = toEye * rsqrt(distSqr);

  // The far sea keeps the flat colour it had: a wave slope that shrinks with
  // distance is what stops the horizon from boiling when the camera climbs.
  float fade = saturate(1.0 - distSqr / (u_surface.z * u_surface.z));

  float3 nA = tex2D(waveA, input.uv.xy + u_scroll.xy).xyz * 2.0 - 1.0;
  float3 nB = tex2D(waveB, input.uv.zw + u_scroll.zw).xyz * 2.0 - 1.0;
  float2 slope = (nA.xy + nB.xy) * (u_wave.x * fade);
  // A vector that is (nearly) straight up is normalised to second order here:
  // z = 1 - |xy|^2/2 is what 1/sqrt(1 + |xy|^2) is, to within a part in ten
  // thousand over the slopes a wave map can reach. Full normalize() costs a
  // reciprocal square root the 2.0 pixel stage cannot spare.
  float3 N = float3(slope.x, slope.y, 1.0 - 0.5 * dot(slope, slope));

  // Schlick: 0.02 straight down, 1.0 at the grazing angle. The fifth power is
  // spelled out as multiplies, which is cheaper than pow() in shader model 2.
  float ndv = saturate(dot(N, V));
  float oneMinus = 1.0 - ndv;
  float oneMinus2 = oneMinus * oneMinus;
  float fresnel = 0.02 + 0.98 * oneMinus2 * oneMinus2 * oneMinus;

  // The reflected view vector. It is unit length because V and N are, so
  // nothing has to be normalised again here.
  float3 R = 2.0 * ndv * N - V;
  float3 sky = lerp(u_skyHor.rgb, u_skyTop.rgb, saturate(R.z));

  // Absorption: the closer the bottom is, the more of it comes back.
  float shallow = exp(-input.params.y / u_wave.w);
  float3 body = input.color.rgb * (0.55 + 0.75 * shallow) + u_shallow.rgb * shallow;

  float3 col = lerp(body, sky, saturate(fresnel * u_surface.y));

  // The sun: a Phong lobe on the reflected view, scaled by how far the sun is
  // above the horizon, so it is a highlight on the water and not a glow.
  float spec = pow(saturate(dot(R, u_sun.xyz)), u_wave.z) * u_sun.w * u_sunCol.w;
  col += u_sunCol.rgb * spec;

  // Foam: a band that is widest at the waterline, torn up by the same wave map
  // so the edge is not a drawn circle.
  float band = saturate(1.0 - input.params.y / u_surface.x);
  float foam = band * band * u_wave.y * (0.55 + 0.75 * nA.x + 0.35 * nB.x);
  col = lerp(col, u_foamCol.rgb, saturate(foam));

  col = lerp(fogColor.rgb, col, input.params.x);

  return float4(col, input.color.a);
}
