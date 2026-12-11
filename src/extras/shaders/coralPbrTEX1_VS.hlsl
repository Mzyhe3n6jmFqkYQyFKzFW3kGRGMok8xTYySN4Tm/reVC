// The same vertex shader for geometry with a second texture coordinate set,
// which is what a lightmapped road has. A D3D9 declaration has to match the
// shader exactly, so this is a separate entry rather than a branch.
#define TEX1
#include "coralPbr_VS.hlsl"
