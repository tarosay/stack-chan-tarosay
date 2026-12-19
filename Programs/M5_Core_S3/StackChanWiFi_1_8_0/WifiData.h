#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// 形式を変更する場合は保存キーも変更する。
namespace sc {
constexpr unsigned LIMIT = 5;
struct Credential {
  char ssid[33];
  char key[64];
};
struct Saved {
  uint8_t count;
  Credential entry[LIMIT];
};
struct Candidate {
  uint32_t magic;
  uint32_t check;
  Credential entry;
};

inline void wipe(void* p, size_t n) {
  auto* b = static_cast<volatile unsigned char*>(p);
  while (n--) *b++ = 0;
}
inline bool validText(const char* s, size_t capacity, size_t minLen) {
  for (size_t i=0; i<capacity; ++i) {
    unsigned char c = s[i];
    if (c == 0) return i >= minLen;
    if (c < 32 || c == 127) return false;
  }
  return false;
}
inline bool valid(const Credential& c) {
  return validText(c.ssid, sizeof c.ssid, 1) && validText(c.key, sizeof c.key, 8);
}
inline bool validList(const Saved& s) {
  if (s.count > LIMIT) return false;
  for (unsigned i=0; i<s.count; ++i) {
    if (!valid(s.entry[i])) return false;
    for (unsigned j=0; j<i; ++j)
      if (!strcmp(s.entry[i].ssid, s.entry[j].ssid)) return false;
  }
  return true;
}
inline int lookup(const Saved& s, const char* ssid) {
  for (unsigned i=0; i<s.count; ++i) if (!strcmp(s.entry[i].ssid,ssid)) return int(i);
  return -1;
}
// 接続確定後だけ呼ぶ。最近成功した順。同じSSIDの更新は1件に集約。
inline bool promote(Saved& s, const Credential& c) {
  int pos = lookup(s,c.ssid);
  if (pos==0 && !strcmp(s.entry[0].key,c.key)) return false;
  Credential copy = c;
  if (pos < 0) {
    if (s.count < LIMIT) ++s.count;
    pos = s.count - 1;
  }
  for (int i=pos; i>0; --i) s.entry[i] = s.entry[i-1];
  s.entry[0] = copy;
  wipe(&copy,sizeof copy);
  return true;
}
inline bool removeAt(Saved& s, unsigned index) {
  if (index>=s.count || s.count>LIMIT) return false;
  for (unsigned i=index+1; i<s.count; ++i) s.entry[i-1]=s.entry[i];
  wipe(&s.entry[--s.count],sizeof(Credential));
  return true;
}
// 再起動をまたぐ一時データの破損検出用。認証・暗号化の用途ではない。
inline uint32_t checksum(const Credential& c) {
  uint32_t h=2166136261u;
  const auto* p=reinterpret_cast<const uint8_t*>(&c);
  for (size_t i=0; i<sizeof c; ++i) h=(h^p[i])*16777619u;
  return h;
}
inline void stage(Candidate& pending, const Credential& c) {
  pending.entry=c;
  pending.check=checksum(c);
  pending.magic=0x53435731u;
}
inline bool consume(Candidate& pending, bool softwareRestart, Credential& out) {
  bool ok=softwareRestart && pending.magic==0x53435731u &&
          pending.check==checksum(pending.entry) && valid(pending.entry);
  if (ok) out=pending.entry;
  wipe(&pending,sizeof pending);
  return ok;
}

inline int hexDigit(char c) {
  if (c>='0' && c<='9') return c-'0';
  if (c>='a' && c<='f') return 10+c-'a';
  if (c>='A' && c<='F') return 10+c-'A';
  return -1;
}
// application/x-www-form-urlencoded。前後の空白を維持し、長すぎる入力を拒否。
inline bool decode(const char* src, char* dst, size_t cap) {
  size_t n=0;
  while (*src) {
    unsigned char c=*src++;
    if (c=='+') c=' ';
    else if (c=='%') {
      if (!src[0] || !src[1]) return false;
      int a=hexDigit(src[0]), b=hexDigit(src[1]);
      if (a<0 || b<0) return false;
      c=uint8_t(a*16+b); src+=2;
    }
    if (n+1>=cap || c<32 || c==127) return false;
    dst[n++]=char(c);
  }
  dst[n]=0;
  return true;
}
enum class FormResult { Accepted, Bad, Full };
inline FormResult parse(char* data, const char* token, const Saved& saved, Credential& c) {
  unsigned seen=0;
  while (data && *data) {
    char* item=data;
    data=strchr(item,'&');
    if (data) *data++=0;
    char* v=strchr(item,'=');
    if (!v) return FormResult::Bad;
    *v++=0;
    unsigned bit=0;
    if (!strcmp(item,"token") && !strcmp(v,token)) bit=1;
    if (!strcmp(item,"ssid") && decode(v,c.ssid,sizeof c.ssid)) bit=2;
    if (!strcmp(item,"key") && decode(v,c.key,sizeof c.key)) bit=4;
    if (!strcmp(item,"replace") && !strcmp(v,"yes")) bit=8;
    if (!bit || (seen&bit)) return FormResult::Bad;
    seen |= bit;
  }
  if ((seen&7)!=7 || !valid(c)) return FormResult::Bad;
  if (saved.count==LIMIT && lookup(saved,c.ssid)<0 && !(seen&8)) return FormResult::Full;
  return FormResult::Accepted;
}
} // namespace sc
