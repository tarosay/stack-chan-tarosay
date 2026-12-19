// StackChan WiFi 1.8.1 / M5Stack CoreS3 + M5Unified
#include "StackNetwork.h"
#include "WavPlayer.h"
#include "MqttPcm.h"

void setup() {
  StackNetwork::begin();
  player::begin();
  netpcm::begin();
}

void loop() {
  StackNetwork::update();  // M5.update, Wi-Fi管理, タッチとプレイヤーの表示
}
