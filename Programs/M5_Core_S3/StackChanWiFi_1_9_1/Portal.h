#pragma once
#include "WifiData.h"
namespace sc {
struct Nearby {
  static constexpr unsigned CAP=12;
  unsigned count=0;
  struct Item { char name[33]; int8_t rssi; };
  Item items[CAP];
  // 同じ名前は最強の1件に集約し、受信強度順で上位12件だけを保持。
  void add(const char* s,int8_t rssi) {
    if (!validText(s,33,1)) return;
    unsigned pos=0;
    while (pos<count && strcmp(items[pos].name,s)) ++pos;
    if (pos<count) {
      if (items[pos].rssi>=rssi) return;
    } else if (count<CAP) ++count;
    else {
      pos=CAP-1;
      if (items[pos].rssi>=rssi) return;
    }
    while (pos && items[pos-1].rssi<rssi) {
      items[pos]=items[pos-1]; --pos;
    }
    strcpy(items[pos].name,s);
    items[pos].rssi=rssi;
  }
};
bool openPortal(const Saved& saved,const Nearby& nearby);
bool submitted();
bool closePortal(Credential& c);
}
