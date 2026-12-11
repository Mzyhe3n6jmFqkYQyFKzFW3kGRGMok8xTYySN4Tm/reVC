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
// shaders reads. Register c12 is not touched by librw's matrix upload, so the
// scale lives there.
//
// Compile from this directory, one entry point at a time:
//   fxc /T vs_3_0 /E Depth   /Fo obj/coralao_Depth_VS.cso    coralao_VS.hlsl
//   fxc /T vs_3_0 /E DepthUV /Fo obj/coralao_DepthUV_VS.cso  coralao_VS.hlsl
// then wrap each .cso in a byte array the way makeinc_hlsl.sh does it. The
// .inc files sit next to this file because obj/ is ignored by git while the
// module includes the array.

float4x4 combinedMat : register(c0);

// x: 1 / far plane, so the packed value is the distance over the prepass range
float4 aoDepth : register(c12);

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
