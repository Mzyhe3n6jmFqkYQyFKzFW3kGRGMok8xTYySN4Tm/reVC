// Coral: the HDR resolve, one entry point per pass, all ps_2_0 so every D3D9
// device the game can start on takes them.
//
//   Bright  downsample the scene four times, keep what is over the threshold
//   Blur    separable five tap blur, one axis per draw
//   Average 4x4 taps into the 16x16 luminance target the adaptation reads
//   Tone    exposure, the tone curve and the bloom, onto the backbuffer
//
// Compile from this directory, one entry point at a time:
//   fxc /T ps_2_0 /E Bright  /Fo obj/coralHDR_Bright_PS.cso  coralHDR.hlsl
//   fxc /T ps_2_0 /E Blur    /Fo obj/coralHDR_Blur_PS.cso    coralHDR.hlsl
//   fxc /T ps_2_0 /E Average /Fo obj/coralHDR_Average_PS.cso coralHDR.hlsl
//   fxc /T ps_2_0 /E Tone    /Fo obj/coralHDR_Tone_PS.cso    coralHDR.hlsl
// then wrap each one in a byte array the way makeinc_hlsl.sh does it. It is one
// .inc per entry point, and they sit next to this file because obj/ is ignored
// by git while the .inc is what the module includes and the build needs:
//   cd obj
//   (echo -n 'static '; xxd -i coralHDR_Tone_PS.cso | grep -v '_len = ') \
//       > ../coralHDR_Tone_PS.inc
//
// The curves below are the same expressions as CoralHDR::ToneCurve in
// src/renderer/CoralHDR.h; keep the two in step.

sampler2D src : register(s0);
sampler2D bloomSrc : register(s1);

// x: exposure (threshold in Bright, unused in Blur and Average)
// y: bloom strength (knee width, unused, unused)
// z: tone map mode
// w: Reinhard white point
float4 params : register(c10);

// xy: one texel of the source, in texture coordinates
float4 step0 : register(c11);

// ACES filmic, Narkowicz's approximation of the ACES RRT+ODT.
float3 Aces(float3 x)
{
	x = max(x, 0.0);
	return saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
}

// Extended Reinhard, white is where the output reaches one.
float3 Reinhard(float3 x, float white)
{
	x = max(x, 0.0);
	return saturate(x * (1.0 + x / (white * white)) / (1.0 + x));
}

float4 Bright(float2 uv : TEXCOORD0) : COLOR0
{
	float3 c = tex2D(src, uv + step0.xy * float2(-1.0, -1.0)).rgb;
	c += tex2D(src, uv + step0.xy * float2( 1.0, -1.0)).rgb;
	c += tex2D(src, uv + step0.xy * float2(-1.0,  1.0)).rgb;
	c += tex2D(src, uv + step0.xy * float2( 1.0,  1.0)).rgb;
	c *= 0.25;

	float l = dot(c, float3(0.2126, 0.7152, 0.0722));
	// Everything over the threshold, with a cosine-free soft knee of width
	// params.y so a surface crossing it does not get a hard edge.
	float soft = saturate((l - params.x + params.y) / (2.0 * params.y + 0.0001));
	float keep = max(l - params.x, soft * soft * params.y * 0.5);
	return float4(c * keep / max(l, 0.0001), 1.0);
}

float4 Blur(float2 uv : TEXCOORD0) : COLOR0
{
	float3 c = tex2D(src, uv).rgb * 0.4;
	c += (tex2D(src, uv + step0.xy).rgb + tex2D(src, uv - step0.xy).rgb) * 0.25;
	c += (tex2D(src, uv + step0.xy * 2.0).rgb +
	      tex2D(src, uv - step0.xy * 2.0).rgb) * 0.05;
	return float4(c, 1.0);
}

float4 Average(float2 uv : TEXCOORD0) : COLOR0
{
	float3 c = 0.0;
	for (int y = 0; y < 4; y++)
		for (int x = 0; x < 4; x++)
			c += tex2D(src, uv + step0.xy * float2(x * 2 - 3, y * 2 - 3)).rgb;

	float l = dot(c * 0.0625, float3(0.2126, 0.7152, 0.0722));
	return float4(l, l, l, 1.0);
}

// The curves on one value. They are applied to a luminance and the colour is
// rescaled, not applied per channel: ACES compresses the red of a blue sky
// harder than its blue, and the ratio that comes out of that reads as cyan. The
// expressions are the same ones CoralHDR::ToneCurve holds.
float AcesY(float x)
{
	x = max(x, 0.0);
	return saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
}

float ReinhardY(float x, float white)
{
	x = max(x, 0.0);
	return saturate(x * (1.0 + x / (white * white)) / (1.0 + x));
}

// Luminance and ratio: curve Y, scale by curvedY/Y, then pull channels that are
// still over one back toward the curved luminance instead of clipping them, so
// the ratio between the channels - the hue - survives both steps.
float3 HueCurve(float3 c)
{
	float Y = dot(c, float3(0.2126, 0.7152, 0.0722));
	float curved;
	if (params.z > 1.5)
		curved = ReinhardY(Y, params.w) / ReinhardY(1.0, params.w);
	else
		curved = AcesY(Y) / AcesY(1.0);
	float3 outC = c * (curved / max(Y, 1e-5));
	float m = max(outC.r, max(outC.g, outC.b));
	if (m > 1.0 && m > curved + 1e-5)
		outC = curved + (outC - curved) * ((1.0 - curved) / (m - curved));
	return outC;
}

float4 Tone(float2 uv : TEXCOORD0) : COLOR0
{
	float3 c = tex2D(src, uv).rgb * params.x +
	           tex2D(bloomSrc, uv).rgb * params.y;

	// The curve is a *scene referred* value: it says how much of white the pixel
	// is worth, not what eight bit number to store. Mode 0 is the engine's own
	// frame and keeps the display values it already has.
	float3 curve = HueCurve(c);
	curve = lerp(saturate(c), curve, step(0.5, params.z));
	/*
	 * The backbuffer is a plain UNORM target, so the resolve has to encode the
	 * display curve itself: without this the frame is displayed linearly and a
	 * night street comes out 3x darker than the LDR frame. White stays white,
	 * which is why the HUD survives it.
	 */
	curve = pow(saturate(curve), 1.0 / 2.2);
	return float4(saturate(curve), 1.0);
}
