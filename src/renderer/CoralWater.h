#ifndef __GTA_CORALWATER_H__
#define __GTA_CORALWATER_H__

// The sea, shaded by a shader instead of the fixed pipeline.
//
// CWaterLevel still builds the geometry - the same sectors, at the same
// heights, with the same vertex colours the timecycle gives them. This module
// takes over how those vertices are lit: two scrolling wave normal maps, a
// Fresnel mix of the water colour and the sky, a sun highlight, absorption by
// the distance to the nearest land and a foam band on that same shoreline.
//
// The call site is CWaterLevel::RenderAndEmptyRenderBuffer, which is where the
// engine hands a finished water batch to RenderWare. It is shared with the boat
// wakes and the seabed pass, which are not water pixels, so it takes a flag:
//
//   void CWaterLevel::RenderAndEmptyRenderBuffer(bool sea) {
//     if (TempBufferVerticesStored) {
//       LittleTest();
//       if (!sea || !CoralWater::DrawSurface(TempBufferRenderVertices,
//                                            TempBufferVerticesStored,
//                                            TempBufferRenderIndexList,
//                                            TempBufferIndicesStored)) {
//         ... the engine's own RwIm3D draw, unchanged ...
//       }
//     }
//     TempBufferIndicesStored = 0;
//     TempBufferVerticesStored = 0;
//   }
//
// Seven flushes are sea surface and pass true: the end of RenderWater, the end
// of RenderTransparentWater, the overflow flush of each of the four flat quad
// emitters (RenderOneFlatSmall/Large/Huge/ExtraHugeWaterPoly) and the overflow
// flush of RenderOneFlatSmallWaterPolyBlended. The other three - the two in
// RenderBoatWakes and the one in RenderOneSlopedUnderWaterPoly - keep the
// default and stay with the engine.
//
// DrawSurface answers false whenever this module is off, was never initialised
// or cannot draw on this backend, and then the engine's path runs to the letter
// as it did before. BeginFrame/EndFrame bracket the pass: BeginFrame takes the
// hour's colours and the camera, and answers false when the frame is not ours.
namespace CoralWater {

// [Coral] Water, WaterWaves, WaterReflection, WaterFoam. The debug menu and the
// settings file both write these directly; SetEnabled is the same switch with a
// line in the log.
extern bool WaterEnabled;
extern float WaterWaves;
extern float WaterReflection;
extern float WaterFoam;

// Creates the shaders and the wave textures. Called on the first frame the
// module is asked to draw, so a player who leaves [Coral] Water off pays
// nothing at all. Answers false if the backend cannot do it.
bool Init();
void Shutdown();

void SetEnabled(bool on);
bool Enabled();

// Once before the water pass. False means: draw the water the engine's way.
bool BeginFrame();

// One batch of water quads, in the engine's own Im3D vertices: world space,
// one colour per vertex, one alpha. Answers true if the batch was drawn here.
bool DrawSurface(const RwIm3DVertex *vertices, int32 numVertices,
                 const RwImVertexIndex *indices, int32 numIndices);

void EndFrame();

// [Coral] Water, WaterWaves, WaterReflection, WaterFoam.
void LoadSettings();
void SaveSettings();

} // namespace CoralWater

#endif
