// StackChanWiFi 1.4.1 / M5Stack CoreS3 + M5Unified
// Wi-Fi 管理のみを試験するスケッチ。接続先とパスワードの埋め込みは不要。
#include "StackNetwork.h"

void setup() {
  StackNetwork::begin();
}

void loop() {
  StackNetwork::update();
}
