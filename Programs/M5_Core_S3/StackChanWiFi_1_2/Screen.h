#pragma once
#include <M5Unified.h>
#include <WiFi.h>
#include "MenuLabels.h"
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
inline void setupAP(const char* name,const char* pass,bool failed) {
  title(failed?"JOIN FAILED / SETUP":"WI-FI  /  SETUP",failed?amber:mint);
  text(10,43,"1  JOIN WI-FI",dim,1);
  text(10,61,name);
  text(10,92,"SETUP PASSWORD",dim,1);
  text(10,110,pass,amber);
  char qr[90];
  snprintf(qr,sizeof qr,"WIFI:T:WPA;S:%s;P:%s;;",name,pass);
  M5.Display.qrcode(qr,198,36,112,3,true);
  memset(qr,0,sizeof qr);
  text(10,149,"2  OPEN IN BROWSER",dim,1);
  text(10,166,"http://192.168.4.1/",mint);
  M5.Display.fillRoundRect(8,197,304,36,8,pane);
  center(207,"Retry saved Wi-Fi",white);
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
