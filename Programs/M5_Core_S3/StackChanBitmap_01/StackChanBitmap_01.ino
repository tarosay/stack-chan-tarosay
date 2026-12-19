// CoreS3 / CoreS3-SE   左 = 顔   中央 = 配色   右 = 表情
// M5Stack_Avatar 0.10.0 の face-and-color をタッチパネル向けに変更。
// ライブラリのソースとライセンスは src/avatar 内。
#include <M5Unified.h>
#include "src/avatar/Avatar.h"
#include "src/avatar/faces/FaceTemplates.hpp"
#include "MyCustomFace.h"
#include "BitmapFace.h"
#include "FaceSelection.h"

using namespace m5avatar;
constexpr uint8_t brightness = 160;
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

void showStart() {
  auto& lcd = M5.Display;
  lcd.setBrightness(brightness);
  lcd.fillScreen(TFT_NAVY);
  lcd.setTextSize(2);
  lcd.setTextColor(TFT_WHITE, TFT_NAVY);
  lcd.setTextDatum(middle_center);
  lcd.drawString("StackChan", 160, 60);
  lcd.drawString("Tap left / center / right", 160, 110);
  lcd.drawString("Face", 53, 174);
  lcd.drawString("Color", 160, 174);
  lcd.drawString("Mood", 267, 174);
  lcd.drawFastVLine(106, 150, 50, TFT_CYAN);
  lcd.drawFastVLine(213, 150, 50, TFT_CYAN);
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  Serial.begin(115200);  // PC がなくても起動する
  if (M5.Display.width() < M5.Display.height()) M5.Display.setRotation(1);
  showStart();
  delay(1200);
  Serial.printf("[1] LCD %dx%d  board=%d  PSRAM=%u\n", M5.Display.width(),
                M5.Display.height(), int(M5.getBoard()), unsigned(ESP.getPsramSize()));

  // LCD の初期化後に Canvas を作る。全ての顔を一度だけ生成する。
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

  // 描画バッファを先に確保する。メモリ不足なら、画面とシリアルの両方に表示。
  for (size_t i = 0; i < nFaces; ++i) {
    if (!faces[i]->prepareCanvas(depth, psramFound())) {
      Serial.printf("Canvas error: %s  heap=%u  freePSRAM=%u\n",
                    faceNames[i], unsigned(ESP.getFreeHeap()), unsigned(ESP.getFreePsram()));
      M5.Display.fillScreen(TFT_RED);
      M5.Display.setTextColor(TFT_WHITE, TFT_RED);
      M5.Display.drawString("Canvas error", 160, 92);
      M5.Display.drawString(faceNames[i], 160, 125);
      M5.Display.drawString("Check PSRAM", 160, 158);
      return;
    }
  }
  Serial.println("[2] 7 canvases ready, RGB565");
  // このプロジェクトでは loop() で描画する。通常の init() とは併用しない。
  avatar->initManual(depth);
  avatar->setFace(faces[selection.face]);
  avatar->setColorPalette(palettes[0]);
  avatar->setRightGaze(0, 0);
  avatar->setLeftGaze(0, 0);
  avatar->draw();
  Serial.println("[3] First frame sent");
  printSelection();
  ready = true;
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

void loop() {
  M5.update();
  if (!ready) { delay(50); return; }
  // シリアルから 0～9 を送ると口の開きを確認できます。0 で閉じます。
  if (Serial.available()) {
    const int ch = Serial.read();
    if ('0' <= ch && ch <= '9') avatar->setMouthOpenRatio((ch - '0') / 9.0f);
  }
  const auto touch = M5.Touch.getDetail();
  bool changed = touch.wasPressed() &&
      selection.tap(touch.x, touch.y, M5.Display.width(), M5.Display.height(),
                    nFaces, nPalettes, nExpressions);
  if (changed) {
    avatar->setFace(faces[selection.face]);
    avatar->setColorPalette(palettes[selection.palette]);
    avatar->setExpression(expressions[selection.expression]);
    printSelection();
  }
  static uint32_t lastFrame = 0;
  const uint32_t now = millis();
  if (changed || now - lastFrame >= frameMs) {
    lastFrame = now;
    animateFace(now);
    avatar->draw();
  }
  delay(2);
}
