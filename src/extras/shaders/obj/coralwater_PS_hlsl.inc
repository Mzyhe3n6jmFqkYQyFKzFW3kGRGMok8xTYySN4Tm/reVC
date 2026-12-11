const char *coralwater_PS_hlsl_src =
"// Coral water, pixel stage.\n"
"//\n"
"// Constants c0 (the frame's fog colour) is librw's; from c20 up the CoralWater\n"
"// module uploads once a frame. Everything that lights the surface comes from\n"
"// the current hour and weather (CTimeCycle), so the sea darkens with the sky\n"
"// instead of keeping a constant glow.\n"
"//\n"
"// The two samplers are procedural normal maps generated at init: their xy hold\n"
"// a slope, their z holds 1, so adding them tilts the up vector the way a wave\n"
"// train would.\n"

"sampler2D waveA : register(s0);\n"
"sampler2D waveB : register(s1);\n"

"float4 fogColor : register(c0);\n"

"float4 u_eye : register(c20);     // xyz camera position\n"
"float4 u_skyTop : register(c21);  // rgb colour at the zenith\n"
"float4 u_skyHor : register(c22);  // rgb colour at the horizon\n"
"float4 u_sun : register(c23);     // xyz direction to the sun, w how far above it\n"
"float4 u_sunCol : register(c24);  // rgb the sun's colour, w specular strength\n"
"float4 u_scroll : register(c25);  // xy offset of A, zw offset of B\n"
"float4 u_wave : register(c26);    // x slope, y foam, z specular power, w depth scale\n"
"float4 u_surface : register(c27); // x foam radius, y reflection, z wave fade distance\n"
"float4 u_foamCol : register(c28); // rgb colour of the foam\n"
"float4 u_shallow : register(c29); // rgb light a shallow bottom gives back\n"

"struct VS_out {\n"
"  float4 pos : POSITION;\n"
"  float4 color : COLOR0;\n"
"  float4 uv : TEXCOORD0;\n"
"  float4 wpos : TEXCOORD1;\n"
"  float4 params : TEXCOORD2;\n"
"};\n"

"float4 main(in VS_out input) : COLOR {\n"
"  float3 toEye = u_eye.xyz - input.wpos.xyz;\n"
"  float distSqr = dot(toEye, toEye);\n"
"  float3 V = toEye * rsqrt(distSqr);\n"

"  // The far sea keeps the flat colour it had: a wave slope that shrinks with\n"
"  // distance is what stops the horizon from boiling when the camera climbs.\n"
"  float fade = saturate(1.0 - distSqr / (u_surface.z * u_surface.z));\n"

"  float3 nA = tex2D(waveA, input.uv.xy + u_scroll.xy).xyz * 2.0 - 1.0;\n"
"  float3 nB = tex2D(waveB, input.uv.zw + u_scroll.zw).xyz * 2.0 - 1.0;\n"
"  float2 slope = (nA.xy + nB.xy) * (u_wave.x * fade);\n"
"  // A vector that is (nearly) straight up is normalised to second order here:\n"
"  // z = 1 - |xy|^2/2 is what 1/sqrt(1 + |xy|^2) is, to within a part in ten\n"
"  // thousand over the slopes a wave map can reach. Full normalize() costs a\n"
"  // reciprocal square root the 2.0 pixel stage cannot spare.\n"
"  float3 N = float3(slope.x, slope.y, 1.0 - 0.5 * dot(slope, slope));\n"

"  // Schlick: 0.02 straight down, 1.0 at the grazing angle. The fifth power is\n"
"  // spelled out as multiplies, which is cheaper than pow() in shader model 2.\n"
"  float ndv = saturate(dot(N, V));\n"
"  float oneMinus = 1.0 - ndv;\n"
"  float oneMinus2 = oneMinus * oneMinus;\n"
"  float fresnel = 0.02 + 0.98 * oneMinus2 * oneMinus2 * oneMinus;\n"

"  // The reflected view vector. It is unit length because V and N are, so\n"
"  // nothing has to be normalised again here.\n"
"  float3 R = 2.0 * ndv * N - V;\n"
"  float3 sky = lerp(u_skyHor.rgb, u_skyTop.rgb, saturate(R.z));\n"

"  // Absorption: the closer the bottom is, the more of it comes back.\n"
"  float shallow = exp(-input.params.y / u_wave.w);\n"
"  float3 body = input.color.rgb * (0.55 + 0.75 * shallow) + u_shallow.rgb * shallow;\n"

"  float3 col = lerp(body, sky, saturate(fresnel * u_surface.y));\n"

"  // The sun: a Phong lobe on the reflected view, scaled by how far the sun is\n"
"  // above the horizon, so it is a highlight on the water and not a glow.\n"
"  float spec = pow(saturate(dot(R, u_sun.xyz)), u_wave.z) * u_sun.w * u_sunCol.w;\n"
"  col += u_sunCol.rgb * spec;\n"

"  // Foam: a band that is widest at the waterline, torn up by the same wave map\n"
"  // so the edge is not a drawn circle.\n"
"  float band = saturate(1.0 - input.params.y / u_surface.x);\n"
"  float foam = band * band * u_wave.y * (0.55 + 0.75 * nA.x + 0.35 * nB.x);\n"
"  col = lerp(col, u_foamCol.rgb, saturate(foam));\n"

"  col = lerp(fogColor.rgb, col, input.params.x);\n"

"  return float4(col, input.color.a);\n"
"}\n"
;
