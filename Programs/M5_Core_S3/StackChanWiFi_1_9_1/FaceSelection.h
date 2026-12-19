#pragma once
#include <stddef.h>

// パネルの見えている部分だけを3等分。x=0..106 / 107..213 / 214..319。
struct FaceSelection {
  size_t face = 0;
  size_t palette = 0;
  size_t expression = 0;

  bool tap(int x, int y, int w, int h, size_t nFaces, size_t nColors, size_t nExpressions) {
    if (x < 0 || y < 0 || x >= w || y >= h) return false;
    switch (x * 3 / w) {
      case 0: face = (face + 1) % nFaces; break;
      case 1: palette = (palette + 1) % nColors; break;
      case 2: expression = (expression + 1) % nExpressions; break;
    }
    return true;
  }
};
