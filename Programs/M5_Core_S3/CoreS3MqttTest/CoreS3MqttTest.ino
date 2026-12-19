// CoreS3 / CoreS3-SE  Windowsモバイルホットスポット経由のMQTT単体試験
// 本番用の設定は変更しません。Wi-Fiのパスワードは起動後にシリアルで入力。
#include <M5Unified.h>
#include <WiFi.h>
#include <esp_random.h>
#include "src/mqtt/PubSubClient.h"

const char* ssid = "yamamoto";
const IPAddress broker(192,168,137,1);
constexpr uint16_t port = 1883;
WiFiClient socketClient;
PubSubClient mqtt(socketClient);
char password[65] = {};
char clientId[32], testTopic[64], challenge[40];
bool matched = false, pendingPong = false, online = false;
uint32_t lastInput = 0;
size_t used = 0;
bool tooLong = false;
uint8_t row = 0;

void header() {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextSize(2);
  M5.Display.setTextWrap(false);
  M5.Display.setTextColor(TFT_CYAN);
  M5.Display.setCursor(4, 4);
  M5.Display.print("CoreS3  MQTT test");
  row = 1;
}

void line(const String& s, uint16_t color = TFT_WHITE) {
  if (row > 10) header();
  M5.Display.setTextColor(color);
  M5.Display.setCursor(4, 4+row++*21);
  M5.Display.print(s);
  Serial.println(s);
}

void incoming(char* topic, uint8_t* payload, unsigned int len) {
  if (!strcmp(topic,testTopic) && len==strlen(challenge) && !memcmp(payload,challenge,len)) {
    matched = true;
  }
  if (!strcmp(topic,"stackchan/ping") && len==4 && !memcmp(payload,"ping",4)) {
    pendingPong = true;
  }
}

void failure(const String& s) {
  line(s,TFT_RED);
  if (mqtt.connected()) mqtt.disconnect();
  socketClient.stop();
  online = false;
  line("Tap: retry",TFT_YELLOW);
}

void runTest() {
  online = false;
  matched = pendingPong = false;
  if (mqtt.connected()) mqtt.disconnect();
  socketClient.stop();
  header();
  line(String("WiFi: ")+ssid);
  if (WiFi.status()!=WL_CONNECTED || WiFi.SSID()!=ssid) {
    WiFi.begin(ssid,password);
  }
  uint32_t start = millis();
  while (WiFi.status()!=WL_CONNECTED || !uint32_t(WiFi.localIP())) {
    if (millis()-start > 16000) {
      WiFi.disconnect(false,false);
      failure("WiFi / DHCP failed");
      line("Or re-enter WiFi key");
      return;
    }
    delay(50);
  }
  line(String("IP ")+WiFi.localIP().toString(),TFT_GREEN);
  line(String("GW ")+WiFi.gatewayIP().toString());
  if (WiFi.gatewayIP()!=broker) {failure("Check hotspot IP");return;}
  line("TCP 192.168.137.1:1883");
  if(!socketClient.connect(broker,port,5000)){failure("TCP failed");return;}
  line("TCP OK",TFT_GREEN);
  snprintf(clientId,sizeof(clientId),"CoreS3-%08lx",(unsigned long)esp_random());
  snprintf(testTopic,sizeof(testTopic),"stackchan/probe/%s",clientId);
  snprintf(challenge,sizeof(challenge),"echo-%08lx",(unsigned long)esp_random());
  if(!mqtt.connect(clientId)){failure(String("MQTT failed ")+mqtt.state());return;}
  line("MQTT connected",TFT_GREEN);
  if(!mqtt.subscribe(testTopic) || !mqtt.subscribe("stackchan/ping") ||
     !mqtt.publish(testTopic,challenge)) {failure("Subscribe/send failed");return;}
  start=millis();
  while(!matched && millis()-start<5000) {
    if(!mqtt.loop())break;
    delay(5);
  }
  if(!matched){failure("MQTT echo failed");return;}
  if(!mqtt.publish("stackchan/test","Hello from CoreS3")){failure("Publish failed");return;}
  online=true;
  line("MQTT ROUND TRIP OK",TFT_GREEN);
  line("Sent: Hello from CoreS3");
  line("Waiting for PC ping");
  line("Tap: repeat",TFT_CYAN);
  Serial.printf("Internal heap free=%u min=%u largest=%u PSRAM free=%u\n",
      unsigned(ESP.getFreeHeap()), unsigned(ESP.getMinFreeHeap()),
      unsigned(ESP.getMaxAllocHeap()), unsigned(ESP.getFreePsram()));
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  Serial.begin(115200);
  if (M5.Display.width() < M5.Display.height()) M5.Display.setRotation(1);
  M5.Display.setBrightness(160);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  mqtt.setServer(broker,port);
  mqtt.setCallback(incoming);
  mqtt.setSocketTimeout(5);
  header();
  line("SSID: yamamoto");
  line("Send WiFi password",TFT_YELLOW);
  line("via Serial Monitor");
  line("115200 baud / Enter");
}

void loop() {
  M5.update();
  // モニターが改行なしでも最後の受信から1秒で確定。パスワードは表示しない。
  static char input[65]={};
  bool submit=false;
  while(Serial.available()) {
    int ch=Serial.read();
    if (ch<0) break;
    if(ch=='\n'||ch=='\r'){if(used){submit=true;break;}continue;}
    if(used<64)input[used++]=char(ch);else tooLong=true;
    lastInput=millis();
  }
  if (used && (submit || millis()-lastInput>1000)) {
    bool valid=!tooLong && used>=8;
    if(valid){input[used]=0;memcpy(password,input,sizeof(input));}
    memset(input,0,sizeof(input));used=0;tooLong=false;
    if(valid){WiFi.disconnect(false,false);delay(150);runTest();}
    else line("Check password length",TFT_RED);
  } else if(password[0] && M5.Touch.getDetail().wasPressed()) {
    runTest();
  }
  if(online){
    if(!mqtt.loop())failure("MQTT disconnected");
    else if(pendingPong) {
      pendingPong=false;
      if(mqtt.publish("stackchan/pong","pong")) {
        header();line("MQTT ROUND TRIP OK",TFT_GREEN);
        line("PC ping -> CoreS3 pong",TFT_GREEN);line("Tap: repeat",TFT_CYAN);
      } else failure("Pong failed");
    }
  }
  delay(5);
}
