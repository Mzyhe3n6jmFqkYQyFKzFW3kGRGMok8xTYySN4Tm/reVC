const char *coralwater_VS_hlsl_src =
"// Coral water, vertex stage.\n"
"//\n"
"// CoralWater.cpp compiles this file's text with d3dcompiler at init, so what\n"
"// ships is this source and not a precompiled object. Shader model 2.0, the\n"
"// lowest the game's D3D9 target allows.\n"
"//\n"
"// The geometry is the water quads CWaterLevel already builds: world space, z\n"
"// up, one colour per vertex and one float per vertex saying how far that point\n"
"// is from the nearest land. Nothing is displaced here; the waves are a normal\n"
"// perturbation in the pixel stage, so the silhouette stays the one the engine's\n"
"// grid draws.\n"
"//\n"
"// c0..c3 and c14 belong to librw: the combined matrix and the fog range, both\n"
"// uploaded by uploadMatrices()/flushCache().\n"

"float4x4 combinedMat : register(c0);\n"
"float4 fogData : register(c14);\n"

"#define fogEnd (fogData.y)\n"
"#define fogRange (fogData.z)\n"
"#define fogDisable (fogData.w)\n"

"// xy = world units per repeat of each wave map\n"
"float4 u_uv : register(c41);\n"

"struct VS_in {\n"
"  float3 pos : POSITION;\n"
"  float4 color : COLOR0;\n"
"  float shore : TEXCOORD0;\n"
"};\n"

"struct VS_out {\n"
"  float4 pos : POSITION;\n"
"  float4 color : COLOR0;\n"
"  float4 uv : TEXCOORD0;   // xy map A, zw map B\n"
"  float4 wpos : TEXCOORD1;\n"
"  float4 params : TEXCOORD2; // x fog, y distance to land\n"
"};\n"

"VS_out main(in VS_in input) {\n"
"  VS_out output = (VS_out)0;\n"

"  output.pos = mul(combinedMat, float4(input.pos, 1.0));\n"
"  output.color = input.color;\n"
"  output.wpos = float4(input.pos, 1.0);\n"

"  // The maps are looked up in world space, not in the engine's scrolling\n"
"  // texture coordinates: the two have to keep an exact offset between them for\n"
"  // the cross-fade of their normals to mean anything.\n"
"  output.uv.xy = input.pos.xy * u_uv.x;\n"
"  output.uv.zw = input.pos.xy * u_uv.y;\n"

"  output.params.x =\n"
"      clamp((output.pos.w - fogEnd) * fogRange, fogDisable, 1.0);\n"
"  output.params.y = input.shore;\n"

"  return output;\n"
"}\n"
;
