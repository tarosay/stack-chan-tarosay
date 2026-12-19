// StackChan WiFi 1.5.1 / M5Stack CoreS3 + M5Unified
#include "StackNetwork.h"
#include "WavPlayer.h"

void setup() {
  StackNetwork::begin();
  player::begin();
}

void loop() {
  StackNetwork::update();  // M5.update, Wi-Fi管理, タッチとプレイヤーの表示
}
