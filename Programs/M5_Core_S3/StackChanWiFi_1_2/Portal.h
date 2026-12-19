#pragma once
#include "WifiData.h"
namespace sc {
struct Nearby {
  unsigned count;
  char names[12][33];
  void add(const char* s) {
    if (count>=12 || !validText(s,33,1)) return;
    for (unsigned i=0;i<count;++i) if (!strcmp(names[i],s)) return;
    strcpy(names[count++],s);
  }
};
bool openPortal(const Saved& saved, const Nearby& nearby);
bool submitted();
bool closePortal(Credential& c);
}
