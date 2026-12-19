#include <M5Unified.h>
#include "src/avatar/Avatar.h"
#include "src/avatar/faces/FaceTemplates.hpp"
#include "MyCustomFace.h"
#include "BitmapFace.h"
#include "FaceSelection.h"

#include "FaceView.h"
#include "SharedBus.h"
#include "Monitor.h"

namespace faceview {
using namespace m5avatar;
M5Canvas* canvas=nullptr;
constexpr uint8_t depth = 16;  // RGB565
constexpr uint32_t frameMs = 40;

Avatar* avatar = nullptr;
Face* faces[7] = {};
ColorPalette palettes[5];
const Expression expressions[] = {
  Expression::Neutral, Expression::Angry, Expression::Sleepy,
  Expression::Happy, Expression::Sad, Expression::Doubt
};
const char* const faceNames[] = {"Native", "Doggy", "Omega", "Girly", "PinkDemon", "Custom", "Bitmap"};
const char* const expressionNames[] = {"Neutral", "Angry", "Sleepy", "Happy", "Sad", "Doubt"};
constexpr size_t nFaces = sizeof(faces) / sizeof(faces[0]);
constexpr size_t nPalettes = sizeof(palettes) / sizeof(palettes[0]);
constexpr size_t nExpressions = sizeof(expressions) / sizeof(expressions[0]);
static_assert(nFaces == sizeof(faceNames) / sizeof(faceNames[0]), "Check face labels");
static_assert(nExpressions == sizeof(expressionNames) / sizeof(expressionNames[0]), "Check expression labels");
FaceSelection selection;
bool ready = false;

void makePalettes() {
  // 0 は標準の白い顔パーツと黒背景
  palettes[1].set(COLOR_PRIMARY, M5.Display.color24to16(0x383838));
  palettes[1].set(COLOR_BACKGROUND, M5.Display.color24to16(0xfac2a8));
  palettes[1].set(COLOR_SECONDARY, TFT_PINK);
  palettes[2].set(COLOR_PRIMARY, TFT_YELLOW);
  palettes[2].set(COLOR_BACKGROUND, TFT_DARKCYAN);
  palettes[3].set(COLOR_PRIMARY, TFT_DARKGREY);
  palettes[3].set(COLOR_BACKGROUND, TFT_WHITE);
  palettes[4].set(COLOR_PRIMARY, TFT_RED);
  palettes[4].set(COLOR_BACKGROUND, TFT_PINK);
}

void printSelection() {
  Serial.printf("face=%s  palette=%u/%u  expression=%s\n",
                faceNames[selection.face], unsigned(selection.palette + 1),
                unsigned(nPalettes), expressionNames[selection.expression]);
}

bool begin() {
  if (ready) return true;
  meter::log("before-avatar");
  static M5Canvas frame;
  // The bitmap and all vector faces paint into this same frame. Keep large
  // allocations out of internal SRAM. An extra word allows end padding.
  void* pixels=heap_caps_malloc(320*240*2+4,meter::external);
  if (!pixels) {
    Serial.println("[AVATAR] PSRAM allocation failed; audio remains available");
    return false;
  }
  frame.setBuffer(pixels,320,240,depth);
  canvas=&frame;
  meter::log("avatar-canvas");
  static Avatar instance;
  avatar = &instance;
  faces[0] = avatar->getFace();
  faces[1] = new DoggyFace();
  faces[2] = new OmegaFace();
  faces[3] = new GirlyFace();
  faces[4] = new PinkDemonFace();
  faces[5] = new MyCustomFace();
  faces[6] = new BitmapFace();
  selection.face = 6;  // ビットマップ顔で起動。左タッチで標準の顔へ。
  makePalettes();

  avatar->initManual(depth);
  avatar->setFace(faces[selection.face]);
  avatar->setColorPalette(palettes[0]);
  avatar->setRightGaze(0, 0);
  avatar->setLeftGaze(0, 0);
  avatar->setMouthOpenRatio(0);
  ready=true;
  printSelection();
  meter::log("avatar-ready");
  return true;
}

void animateFace(uint32_t now) {
  static uint32_t lastBlink = 0, blinkInterval = 3600;
  static uint32_t lastGaze = 0, gazeInterval = 2500;
  static bool closed = false;
  if (now - lastBlink >= blinkInterval) {
    closed = !closed;
    avatar->setEyeOpenRatio(closed ? 0.0f : 1.0f);
    lastBlink = now;
    blinkInterval = closed ? 180 : random(2500, 4501);
  }
  if (now - lastGaze >= gazeInterval) {
    float v = random(-100, 101) / 100.0f;
    float h = random(-100, 101) / 100.0f;
    avatar->setLeftGaze(v, h);
    avatar->setRightGaze(v, h);
    lastGaze = now;
    gazeInterval = random(700, 2501);
  }
  avatar->setBreath(sinf((now % 3300U) * (2.0f * PI / 3300.0f)));
}

void select(int x,int y) {
  if (!ready || !selection.tap(x,y,320,240,nFaces,nPalettes,nExpressions)) return;
  avatar->setFace(faces[selection.face]);
  avatar->setColorPalette(palettes[selection.palette]);
  avatar->setExpression(expressions[selection.expression]);
  printSelection();
}

static void key(int x,const char* name,uint16_t bg,uint16_t ink) {
  canvas->fillRoundRect(x,5,70,29,9,bg);
  canvas->setTextColor(ink);
  canvas->setTextSize(2);
  canvas->setCursor(x+35-int(strlen(name))*6,12);
  canvas->print(name);
}

void refresh(float mouth,bool playing,bool force) {
  static uint32_t last=0;
  static bool first=true;
  const uint32_t now=millis();
  if (!ready || (!force && now-last<frameMs)) return;
  last=now;
  animateFace(now);
  avatar->setMouthOpenRatio(mouth);
  avatar->drawTo(canvas);
  key(6,"<MENU",0x1187,0xf7be);
  key(244,playing?"STOP":"PLAY",playing?0xfe49:0x66f8,0x08e4);
  {
    // SD and LCD share the bus. Keep eye/mouth drawing outside the lock.
    bus::Guard lock;
    canvas->pushSprite(&M5.Display,0,0);
  }
  if (first) {first=false;meter::log("avatar-first-frame");}
}
} // namespace faceview
