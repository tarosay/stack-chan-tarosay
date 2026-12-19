#pragma once
#include <M5Unified.h>
#include <WiFi.h>
#include "SetupLabels.h"
#include "WifiData.h"
#include "esp_heap_caps.h"

namespace screen {
constexpr uint16_t bg=0x08E4, pane=0x1187, mint=0x66F8, white=0xF7BE, dim=0xA5F8, amber=0xFE49;
inline void label(int cx,int cy,const jp::Label& s,uint16_t color=white) {
  M5.Display.drawBitmap(cx-s.w/2,cy-s.h/2,s.bits,s.w,s.h,color);
}
inline void text(int x,int y,const char* s,uint16_t color=white,int size=2) {
  auto& d=M5.Display;
  d.setTextColor(color); d.setTextSize(size);
  d.setCursor(x,y); d.print(s);
}
inline void center(int y,const char* s,uint16_t color,int size=2) {
  text((320-6*size*int(strlen(s)))/2,y,s,color,size);
}
inline void title(const char* s,uint16_t color=mint) {
  M5.Display.fillScreen(bg);
  M5.Display.fillRect(0,0,320,30,pane);
  M5.Display.fillCircle(13,14,4,color);
  text(27,7,s,color);
}
inline void heap(const char* phase) {
  constexpr uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
  Serial.printf("[MEM] %s free=%u min=%u largest=%u PSRAM=%u\n",phase,
      unsigned(heap_caps_get_free_size(caps)),unsigned(heap_caps_get_minimum_free_size(caps)),
      unsigned(heap_caps_get_largest_free_block(caps)),unsigned(ESP.getFreePsram()));
}
inline void safeLabel(char* out,const char* in,size_t cap) {
  size_t j=0;
  for (; j+1<cap && in[j]; ++j) {
    unsigned char c=in[j];
    out[j]=(c>=32 && c<=126)?char(c):'?';
  }
  if (j && in[j]) out[j-1]='~';
  out[j]=0;
}
class Terminal {
  struct Line { char s[26]; uint16_t ink; };
  Line lines[9]{};
  unsigned count=0;
public:
  void start() {
    count=0; title("WI-FI  /  LOG");
    Serial.println("\n--- StackChan WiFi ---");
  }
  void log(const String& s, uint16_t color=white) {
    Serial.println(s);
    bool roll=count==9;
    if (roll) { memmove(lines,lines+1,8*sizeof(Line)); --count; }
    auto& l=lines[count++];
    safeLabel(l.s,s.c_str(),sizeof l.s); l.ink=color;
    auto& d=M5.Display;
    d.startWrite();
    for (unsigned i=roll?0:count-1;i<count;++i) {
      int y=38+i*22;
      d.fillRect(0,y,320,19,bg);
      text(8,y,lines[i].s,lines[i].ink);
    }
    d.endWrite();
  }
};
// 端末が設定用APに参加したらURL用QRへ、離脱したら同じWi-Fi用QRへ戻る。
inline void setupAP(const char* name,const char* pass,bool failed,bool connected) {
  auto& d=M5.Display;
  d.fillScreen(bg);
  const uint16_t bar=connected?mint:(failed?amber:pane);
  d.fillRect(0,0,320,36,bar);
  const uint16_t ink=bar==pane?white:bg;
  text(12,10,connected?"2/2":"1/2",ink);
  label(169,18,connected?jp::phone:(failed?jp::again:jp::waiting),ink);
  if (connected) {
    d.fillCircle(295,18,11,bg);
    for (int i=0;i<3;++i) {
      d.drawLine(289,17+i,293,21+i,mint);
      d.drawLine(293,21+i,301,13+i,mint);
    }
    label(82,65,jp::setupWeb,white);
    label(82,94,jp::second,mint);
    text(48,121,"http://",dim,1);
    text(16,136,"192.168.4.1",white);
    label(82,176,jp::chooseNet,dim);
    d.qrcode("http://192.168.4.1/",165,43,148,2,true);
  } else {
    label(82,60,jp::setupWifi,white);
    label(82,85,jp::camera,mint);
    text(16,109,name,white);
    label(82,145,jp::password,dim);
    text(10,161,pass,amber);
    char qr[90];
    snprintf(qr,sizeof qr,"WIFI:T:WPA;S:%s;P:%s;;",name,pass);
    // 固定長の設定用SSIDと鍵はQRバージョン3。四辺に4セル分の白い余白を確保。
    d.fillRect(165,43,148,148,TFT_WHITE);
    d.qrcode(qr,181,59,116,3,false);
    sc::wipe(qr,sizeof qr);
  }
  d.fillRoundRect(8,197,304,36,8,pane);
  label(160,215,jp::retry,white);
}
inline void address(bool saved) {
  title(saved?"WI-FI  /  CONNECTED":"ONLINE / NOT SAVED",saved?mint:amber);
  char label[26]; safeLabel(label,WiFi.SSID().c_str(),sizeof label);
  center(46,label,white);
  center(76,"IP ADDRESS",dim,1);
  center(96,WiFi.localIP().toString().c_str(),mint,3);
  snprintf(label,sizeof label,"CH %d    %d dBm",int(WiFi.channel()),int(WiFi.RSSI()));
  center(138,label,white);
  M5.Display.fillRoundRect(8,169,304,38,8,pane);
  center(180,"Tap for Stack-chan",white);
  screen::label(160,223,jp::hint,dim);
}
// アバター結合時にここを置換。現在は接続後の画面遷移だけを確認する。
inline void stackMode() {
  title("STACK-CHAN  /  READY");
  M5.Display.fillRoundRect(40,56,240,122,28,pane);
  M5.Display.fillCircle(100,108,11,mint);
  M5.Display.fillCircle(220,108,11,mint);
  M5.Display.fillRoundRect(145,130,30,6,3,white);
  center(196,"Tap for IP address",white);
  screen::label(160,223,jp::hint,dim);
}
}
