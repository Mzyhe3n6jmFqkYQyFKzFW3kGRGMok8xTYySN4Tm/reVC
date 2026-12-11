#include "standardConstants.h"

// One vertex shader for everything Coral shades; the lighting is per pixel.
//
// A D3D9 vertex declaration has to match the shader's input exactly, and the
// geometry this runs on does not all carry the same attributes: the world is
// prelit and has no normals at all, and only a lightmapped road has a second
// texture coordinate set. That is why this source is compiled more than once
// with NO_NORMAL and TEX1, and the pipeline picks the one that matches the
// geometry it is about to draw. The skinned ped variant is coralPbrSkin_VS.
struct VS_in
{
	float4 Position		: POSITION;
#ifndef NO_NORMAL
	float3 Normal		: NORMAL;
#endif
	float2 TexCoord		: TEXCOORD0;
#ifndef NO_COLOR
	float4 Prelight		: COLOR0;
#endif
#ifdef TEX1
	float2 TexCoord1	: TEXCOORD1;
#endif
};

struct VS_out {
	float4 Position		: POSITION;
	float3 TexCoord0	: TEXCOORD0;	// xy: uv, z: fog
	float2 TexCoord1	: TEXCOORD1;
	float3 WorldPos		: TEXCOORD2;
	float3 Normal		: TEXCOORD3;
	float4 Color		: COLOR0;
	// The pixel's place on the frame, so the fragment stage can read the sky
	// occlusion CoralAO built for this camera: it is a screen space buffer and
	// nothing else in this shader knows where the pixel is.
	float2 ScreenUV		: TEXCOORD4;
};

VS_out main(in VS_in input)
{
	VS_out output;

	output.Position = mul(combinedMat, input.Position);
	output.WorldPos = mul(worldMat, input.Position).xyz;
	// Clip space to the frame: x in -w..w, y in w..-w, so v is flipped.
	output.ScreenUV = output.Position.xy / max(output.Position.w, 1e-4) *
	                  float2(0.5, -0.5) + 0.5;
#ifndef NO_NORMAL
	output.Normal = mul(normalMat, input.Normal);
#else
	// Nothing to light with; the fragment stage treats a zero normal as the
	// derived, per-triangle normal it is.
	output.Normal = float3(0.0, 0.0, 0.0);
#endif

	output.TexCoord0.xy = input.TexCoord;
	output.TexCoord0.z = clamp((output.Position.w - fogEnd)*fogRange, fogDisable, 1.0);
#ifdef TEX1
	output.TexCoord1 = input.TexCoord1;
#else
	output.TexCoord1 = float2(0.0, 0.0);
#endif
	// The vertex colour is only a tint on the albedo now. The fragment stage
	// lights the texture with Coral's sun, sky and lamps, and adds no engine
	// brightness of any kind - so the bake is flattened to a colour, not used as
	// exposure.
	float4 tint = float4(1.0, 1.0, 1.0, 1.0);
#ifndef NO_COLOR
	tint = input.Prelight;
#endif
	output.Color = tint;

	return output;
}
