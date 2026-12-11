// Coral water, vertex stage.
//
// CoralWater.cpp compiles this file's text with d3dcompiler at init, so what
// ships is this source and not a precompiled object. Shader model 2.0, the
// lowest the game's D3D9 target allows.
//
// The geometry is the water quads CWaterLevel already builds: world space, z
// up, one colour per vertex and one float per vertex saying how far that point
// is from the nearest land. Nothing is displaced here; the waves are a normal
// perturbation in the pixel stage, so the silhouette stays the one the engine's
// grid draws.
//
// c0..c3 and c14 belong to librw: the combined matrix and the fog range, both
// uploaded by uploadMatrices()/flushCache().

float4x4 combinedMat : register(c0);
float4 fogData : register(c14);

#define fogEnd (fogData.y)
#define fogRange (fogData.z)
#define fogDisable (fogData.w)

// xy = world units per repeat of each wave map
float4 u_uv : register(c41);

struct VS_in {
  float3 pos : POSITION;
  float4 color : COLOR0;
  float shore : TEXCOORD0;
};

struct VS_out {
  float4 pos : POSITION;
  float4 color : COLOR0;
  float4 uv : TEXCOORD0;   // xy map A, zw map B
  float4 wpos : TEXCOORD1;
  float4 params : TEXCOORD2; // x fog, y distance to land
};

VS_out main(in VS_in input) {
  VS_out output = (VS_out)0;

  output.pos = mul(combinedMat, float4(input.pos, 1.0));
  output.color = input.color;
  output.wpos = float4(input.pos, 1.0);

  // The maps are looked up in world space, not in the engine's scrolling
  // texture coordinates: the two have to keep an exact offset between them for
  // the cross-fade of their normals to mean anything.
  output.uv.xy = input.pos.xy * u_uv.x;
  output.uv.zw = input.pos.xy * u_uv.y;

  output.params.x =
      clamp((output.pos.w - fogEnd) * fogRange, fogDisable, 1.0);
  output.params.y = input.shore;

  return output;
}
