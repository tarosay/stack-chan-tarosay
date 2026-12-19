#pragma once
#include <stdint.h>
namespace mqttConfig {
constexpr bool enabled=true;
constexpr char deviceId[]="M5-a";   // Node-RED の flow.MyID と一致させる
// ラズパイを UDP で探索。固定IPだけで運用するときは false。
constexpr bool discovery=false;
constexpr uint16_t discoveryPort=45678;
// 探索失敗時・探索無効時の接続先（Windows ホットスポットの例）
constexpr char host[]="192.168.137.60";
constexpr uint16_t port=1883;
// 信頼できるLAN内の平文MQTT。認証設定時は固定接続先だけを使用。
constexpr char username[]="";
constexpr char password[]="";
}
