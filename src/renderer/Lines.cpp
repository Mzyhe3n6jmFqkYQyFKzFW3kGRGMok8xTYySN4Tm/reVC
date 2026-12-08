#include "common.h"

#include "Lines.h"
#include "main.h"

// This is super inefficient, why split the line into segments at all?
void CLines::RenderLineWithClipping(float x1, float y1, float z1, float x2,
                                    float y2, float z2, uint32 c1, uint32 c2) {
  static RwIm3DVertex v[2];
  RwRGBA col1;
  col1.red = c1 >> 24;
  col1.green = c1 >> 16;
  col1.blue = c1 >> 8;
  col1.alpha = c1;
  RwRGBA col2;
  col2.red = c2 >> 24;
  col2.green = c2 >> 16;
  col2.blue = c2 >> 8;
  col2.alpha = c2;

  RwIm3DVertexSetRGBA(&v[0], col1.red, col1.green, col1.blue, col1.alpha);
  RwIm3DVertexSetRGBA(&v[1], col2.red, col2.green, col2.blue, col2.alpha);
  RwIm3DVertexSetPos(&v[0], x1, y1, z1);
  RwIm3DVertexSetPos(&v[1], x2, y2, z2);
  LittleTest();
  if (RwIm3DTransform(v, 2, nil, 0)) {
    RwIm3DRenderLine(0, 1);
    RwIm3DEnd();
  }
}
