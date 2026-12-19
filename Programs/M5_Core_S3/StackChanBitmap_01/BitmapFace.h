#pragma once
#include "src/avatar/Face.h"
#include "src/portrait/FaceImage.h"

namespace m5avatar {

// 画像を固定し、目・眉・口を重ねる。単色での消去は不要。
class BitmapFace final : public Face {
  static constexpr uint16_t ink = 0x30e2;   // こげ茶
  static constexpr uint16_t light = 0xffdf;
  static constexpr uint16_t pink = 0xfbce;

  // 丸い線端の二次ベジェ。輪郭を消すための背景色は使わない。
  static void curve(M5Canvas& c, int x0, int y0, int cx, int cy, int x1, int y1,
                    int r, uint16_t color) {
    for (int t = 0; t <= 40; ++t) {
      int u = 40 - t;
      int x = (u*u*x0 + 2*u*t*cx + t*t*x1 + 800) / 1600;
      int y = (u*u*y0 + 2*u*t*cy + t*t*y1 + 800) / 1600;
      c.fillCircle(x, y, r, color);
    }
  }

  static void eye(M5Canvas& c, int x, int y, int side, float open, Gaze gaze,
                  Expression mood, uint16_t iris) {
    int bx = x - side * 2;
    int by = y - 32;
    int tilt = 0;
    if (mood == Expression::Angry) tilt = 7;
    if (mood == Expression::Sad)   tilt = -6;
    if (mood == Expression::Doubt) {
      by += side * 7;
      tilt = side * 4;
    }
    if (mood != Expression::Happy && mood != Expression::Sleepy)
      curve(c, bx + side*12, by-tilt, bx, by-5, bx-side*12, by+tilt, 1, ink);

    if (open < 0.1f || mood == Expression::Happy || mood == Expression::Sleepy) {
      int bend = mood == Expression::Happy ? -24 : 11;
      curve(c, x-19,y+4, x,y+4+bend, x+19,y+4, 2, ink);
      return;
    }
    // 眼球と瞳のハイライト。視線移動中も瞳が輪郭から出ない幅に制限。
    int ry = (mood == Expression::Doubt && side > 0) ? 13 : 21;
    ry = 3 + int((ry-3)*open);
    int px = x + int(gaze.getHorizontal()*4);
    int py = y + int(gaze.getVertical()*3);
    c.fillEllipse(x, y, 19, ry, ink);
    c.fillEllipse(x, y+1, 16, ry-2, iris);
    c.fillEllipse(px, py-1, 11, ry*2/3, uint16_t(0x1081));
    c.fillCircle(px-5, py-ry/3, 5, light);
    c.fillCircle(px+6, py+ry/4, 2, light);
    if (mood == Expression::Sad)
      c.fillCircle(x+side*13, y+19, 4, uint16_t(0x859f));
  }

  static void mouth(M5Canvas& c, int x, int y, Expression mood, float ratio) {
    if (portrait::catNose) {
      c.fillTriangle(x-7,y-12,x+7,y-12,x,y-5,ink);
      c.fillEllipse(x,y-12,7,3,ink);
      c.fillEllipse(x-1,y-12,4,1,pink);
      c.fillRect(x-1,y-6,3,7,ink);
    }
    int h = int(ratio * 13);
    if (mood == Expression::Happy) h += 5;
    if (h > 0) {
      c.fillEllipse(x,y+h+2,14,h+2,ink);
      c.fillEllipse(x,y+h+h/2+2,9,1+h/2,pink);
    }
    if (mood == Expression::Sad || mood == Expression::Angry) {
      curve(c,x-18,y+7,x,y-6,x+18,y+7,1,ink);
    } else if (mood == Expression::Doubt) {
      curve(c,x-14,y+2,x,y+6,x+16,y-3,1,ink);
    } else if (portrait::catNose) {
      curve(c,x-21,y+1,x-12,y+13,x,y,1,ink);
      curve(c,x,y,x+12,y+13,x+21,y+1,1,ink);
    } else {
      curve(c,x-19,y,x,y+17,x+19,y,1,ink);
    }
  }

 protected:
  void drawParts(M5Canvas* canvas, DrawContext* ctx) override {
    using namespace portrait;
    auto& c = *canvas;
    // 元データは通常の RGB565。M5GFX に転送時のバイト順変換を任せる。
    c.setSwapBytes(true);
    c.pushImage(0, 0, 320, 240, pixels);
    c.setSwapBytes(false);

    // 既存の配色を選んだとき、この顔だけは瞳の色を変更する。
    uint16_t iris = 0x9b84;  // 琥珀
    switch (ctx->getColorPalette()->get(COLOR_PRIMARY)) {
      case 0x39c7:      iris = 0x0452; break;
      case TFT_YELLOW:  iris = 0x530f; break;
      case TFT_DARKGREY:iris = 0x83b5; break;
      case TFT_RED:     iris = 0xc24b; break;
    }
    const int dy = int(2.5f * ctx->getBreath());
    auto mood = ctx->getExpression();
    eye(c, eye1X, eyeY+dy, -1, ctx->getRightEyeOpenRatio(), ctx->getRightGaze(), mood, iris);
    eye(c, eye2X, eyeY+dy,  1, ctx->getLeftEyeOpenRatio(),  ctx->getLeftGaze(),  mood, iris);
    mouth(c, mouthX, mouthY+dy, mood, ctx->getMouthOpenRatio());
  }
};
}  // namespace m5avatar
