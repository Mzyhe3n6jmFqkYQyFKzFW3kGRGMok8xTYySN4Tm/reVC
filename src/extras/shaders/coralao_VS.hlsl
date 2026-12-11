// Coral's ambient occlusion depth prepass: the visible atomics are drawn once
// more into a half resolution target, and every pixel gets the camera distance
// of the nearest surface packed into red and green. There is no depth texture
// to read on either backend, so this is the depth buffer the AO pass sees.
//
// Two entry points, because a D3D9 vertex declaration has to match the shader's
// input exactly and not every geometry in the visible list carries a texture
// coordinate set:
//
//   Depth    POSITION only
//   DepthUV  POSITION and TEXCOORD0, so the pixel stage can alpha test the
//            leaves, the fences and the railings that the world draws as
//            textured quads
//
// The distance is clip space w, which for this engine's projection is the
// camera distance in metres - the same value the fog term of the Coral vertex
// shaders reads. The scale lives in c48, past every register librw's own
// uploads write (the matrices are c0..c11, the material c12, the lighting
// c13..c40), so the prepass cannot leave a wrong value behind for the world
// draw that follows it. c12 is *not* free: it is librw's material colour, and
// reading it here was what made the prepass write the far plane everywhere.
//
// Compile from this directory, one entry point at a time:
//   fxc /T vs_3_0 /E Depth   /Fo obj/coralao_Depth_VS.cso    coralao_VS.hlsl
//   fxc /T vs_3_0 /E DepthUV /Fo obj/coralao_DepthUV_VS.cso  coralao_VS.hlsl
// then wrap each .cso in a byte array the way makeinc_hlsl.sh does it; or let
// `python make_incs.py --hlsl` do all of it, which is what the build expects.
// The arrays land in obj/ and the module includes them from there.

float4x4 combinedMat : register(c0);

// x: 1 / the prepass range in metres, so the packed value is the distance over
// that range and anything beyond it saturates to 1, which is background.
float4 aoDepth : register(c48);

struct VS_in
{
	float4 Position : POSITION;
};

struct VS_inUV
{
	float4 Position : POSITION;
	float2 TexCoord : TEXCOORD0;
};

struct VS_out
{
	float4 Position : POSITION;
	float  Depth    : TEXCOORD0;
};

struct VS_outUV
{
	float4 Position : POSITION;
	float  Depth    : TEXCOORD0;
	float2 TexCoord : TEXCOORD1;
};

VS_out Depth(in VS_in input)
{
	VS_out output;
	output.Position = mul(combinedMat, input.Position);
	output.Depth = output.Position.w * aoDepth.x;
	return output;
}

VS_outUV DepthUV(in VS_inUV input)
{
	VS_outUV output;
	output.Position = mul(combinedMat, input.Position);
	output.Depth = output.Position.w * aoDepth.x;
	output.TexCoord = input.TexCoord;
	return output;
}
