#pragma once
#include "src/avatar/faces/FaceTemplates.hpp"

namespace m5avatar {
// BoundingRect の引数は (y, x)。目・口・眉の大きさをここで調整できます。
class MyCustomFace : public Face {
 public:
  MyCustomFace()
      : Face(new UShapeMouth(44, 44, 0, 16), new BoundingRect(222, 160),
             new EllipseEye(32, 32, false), new BoundingRect(163, 64),
             new EllipseEye(32, 32, true),  new BoundingRect(163, 256),
             new BowEyebrow(64, 20, false), new BoundingRect(163, 64),
             new BowEyebrow(64, 20, true),  new BoundingRect(163, 256)) {}
};
}  // namespace m5avatar
