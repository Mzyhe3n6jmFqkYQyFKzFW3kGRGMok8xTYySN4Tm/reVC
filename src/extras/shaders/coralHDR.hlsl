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

// x: 1 / the tone curve at the white point (ACES)
// y: 1 / the tone curve at the white point (Reinhard)
// The white point is a constant of the frame, not of the pixel, so its reciprocal
// arrives precomputed: evaluating the curve at a register value in the shader
// costs the three instructions this pass does not have.
float4 curveWhite : register(c12);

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

// Luminance and ratio: curve Y, scale by curvedY/Y, then bring a channel that is
// still over one down by scaling the whole colour rather than clipping it, so the
// ratio between the channels - the hue - survives both steps.
float3 HueCurve(float3 c)
{
	float Y = dot(c, float3(0.2126, 0.7152, 0.0722));
	float curved;
	// Divided by the curve at the white point, not at one. White is the light
	// that should read as white, and the frame is scene referred: at noon the
	// sun is three times the light of a white surface, so normalising at one
	// pressed every value from a bright wall to the sun into the last two codes.
	// The HUD is drawn after the resolve, so nothing here has to stay at 255.
	if (params.z > 1.5)
		curved = ReinhardY(Y, params.w) * curveWhite.y;
	else
		curved = AcesY(Y) * curveWhite.x;
	float3 outC = c * (curved / max(Y, 1e-5));
	float m = max(outC.r, max(outC.g, outC.b));
	/*
	 * A saturated colour can come out of the luminance step with a channel above
	 * one - a blue sky, a sodium lamp - and the frame has no room for it.
	 *
	 * The first version pulled those channels back so that the largest landed on
	 * exactly 1.0. That does keep the hue, but it lands a whole region on the
	 * same code: at noon the sky's blue channel sat at 255 over 16% of the sky
	 * band, which is a flat white patch, not a highlight. So the largest channel
	 * goes *through the same shoulder* instead - it is tone mapped like the
	 * luminance - and the colour is scaled to it. The hue is untouched (uniform
	 * scale), the gradient survives, and only light above the white point times
	 * the shoulder's reach reaches the top code.
	 */
	if (m > 1.0) {
		float mMapped;
		if (params.z > 1.5)
			mMapped = ReinhardY(m, params.w) * curveWhite.y;
		else
			mMapped = AcesY(m) * curveWhite.x;
		outC *= mMapped / m;
	}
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
	 * night street comes out 3x darker than the LDR frame. The HUD, the radar
	 * and the frontend are drawn after this pass, so they are not in the target
	 * and need nothing from it.
	 */
	curve = pow(saturate(curve), 1.0 / 2.2);
	return float4(saturate(curve), 1.0);
}
