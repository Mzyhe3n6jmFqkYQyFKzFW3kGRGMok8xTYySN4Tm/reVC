// The world variant for geometry the map does not prelight (most mod buildings):
// no NORMAL and no COLOR0 in the declaration, so the shader must not ask for
// them. The lit colour is the material colour times the frame ambient.
#define NO_NORMAL
#define NO_COLOR
#include "coralPbr_VS.hlsl"
