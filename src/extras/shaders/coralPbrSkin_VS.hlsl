#include "standardConstants.h"

// A skinned ped: the same vertex shader as coralPbr_VS, with the mesh pulled
// through the bone palette first. Vice City's peds are clumps of atomics, some
// rigid and some skinned, and both carry their own normals - which is why a ped
// can be lit properly instead of keeping the stock bake.
//
// The palette starts where librw's own skin shader puts it, c41, so the module
// can upload it with the skin plugin's uploadSkinMatrices and the two agree.
float4x3 boneMatrices[64] : register(c41);

struct VS_in
{
	float4 Position		: POSITION;
	float3 Normal		: NORMAL;
	float2 TexCoord		: TEXCOORD0;
	float4 Prelight		: COLOR0;
	float4 Weights		: BLENDWEIGHT;
	int4 Indices		: BLENDINDICES;
};

struct VS_out {
	float4 Position		: POSITION;
	float3 TexCoord0	: TEXCOORD0;	// xy: uv, z: fog
	float2 TexCoord1	: TEXCOORD1;
	float3 WorldPos		: TEXCOORD2;
	float3 Normal		: TEXCOORD3;
	float4 Color		: COLOR0;
	float2 ScreenUV		: TEXCOORD4;	// for the sky occlusion, see coralPbr_VS
};

VS_out main(in VS_in input)
{
	VS_out output;

	float3 skinVertex = float3(0.0, 0.0, 0.0);
	float3 skinNormal = float3(0.0, 0.0, 0.0);
	[unroll] for(int j = 0; j < 4; j++){
		float4x3 m = boneMatrices[input.Indices[j]];
		skinVertex += mul(input.Position, m).xyz * input.Weights[j];
		skinNormal += mul(input.Normal, (float3x3)m) * input.Weights[j];
	}

	output.Position = mul(combinedMat, float4(skinVertex, 1.0));
	output.WorldPos = mul(worldMat, float4(skinVertex, 1.0)).xyz;
	output.Normal = mul(normalMat, skinNormal);
	output.ScreenUV = output.Position.xy / max(output.Position.w, 1e-4) *
	                  float2(0.5, -0.5) + 0.5;

	output.TexCoord0.xy = input.TexCoord;
	output.TexCoord0.z = clamp((output.Position.w - fogEnd)*fogRange, fogDisable, 1.0);
	output.TexCoord1 = float2(0.0, 0.0);
	output.Color = input.Prelight;

	return output;
}
