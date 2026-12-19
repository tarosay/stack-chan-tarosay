#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

namespace wav {
struct Format {
  uint32_t hz=0, offset=0, bytes=0;
  uint16_t channels=0;
  uint32_t frame() const {return channels*2;}
  uint32_t duration(uint32_t n) const {return uint64_t(n)*1000/(hz*frame());}
};
inline uint16_t le16(const uint8_t* b) {return uint16_t(b[0]) | (uint16_t(b[1])<<8);}
inline uint32_t le32(const uint8_t* b) {return le16(b) | (uint32_t(le16(b+2))<<16);}

// Return nullptr on success. Bound every offset by both the RIFF and physical sizes.
// The reader implements readAt(offset,dst,bytes), for SD files or a PSRAM buffer.
template<class Source> const char* parse(Source& src,uint32_t size,Format& fmt) {
  fmt={};
  uint8_t h[16];
  if (size<12 || !src.readAt(0,h,12)) return "Short WAV";
  if (memcmp(h,"RIFF",4) || memcmp(h+8,"WAVE",4)) return "Not RIFF/WAVE";
  const uint32_t body=le32(h+4);
  if (body>size-8 || body<4) return "Bad RIFF length";
  const uint32_t end=body+8;
  bool haveFmt=false,haveData=false;
  uint32_t pos=12;
  for (int i=0;i<512 && end-pos>=8;++i) {
    if (!src.readAt(pos,h,8)) return "Header read error";
    uint32_t n=le32(h+4);
    pos+=8;
    if (n>end-pos) return "Truncated chunk";
    if (memcmp(h,"fmt ",4)==0 && !haveFmt) {
      if (n<16 || !src.readAt(pos,h,16)) return "Bad fmt chunk";
      fmt.channels=le16(h+2);
      fmt.hz=le32(h+4);
      if (le16(h)!=1 || le16(h+14)!=16) return "Use PCM 16-bit";
      if (fmt.channels!=1 && fmt.channels!=2) return "Use mono/stereo";
      if (fmt.hz<8000 || fmt.hz>48000) return "Rate: 8-48 kHz";
      if (le16(h+12)!=fmt.frame() || le32(h+8)!=fmt.hz*fmt.frame()) return "Bad PCM alignment";
      haveFmt=true;
    } else if (!memcmp(h,"data",4) && !haveData) {
      fmt.offset=pos;
      fmt.bytes=n;
      haveData=true;
    }
    if (haveData && haveFmt) {
      if (!fmt.bytes || fmt.bytes%fmt.frame()) return "Bad PCM length";
      return nullptr;
    }
    pos+=n;
    if ((n&1) && pos<end) ++pos;
  }
  return "Missing fmt/data";
}
inline void put32(uint8_t* b,uint32_t v) {
  for (int i=0;i<4;i++) b[i]=uint8_t(v>>(8*i));
}
// Three notes separated by silence. Generated only for DEMO, never written to flash.
constexpr unsigned demoRate=24000, demoSamples=demoRate*3, demoSize=44+demoSamples*2;
inline void makeDemo(uint8_t* p) {
  memset(p,0,44);
  memcpy(p,"RIFF",4); put32(p+4,demoSize-8);
  memcpy(p+8,"WAVEfmt ",8); put32(p+16,16);
  p[20]=1; p[22]=1; put32(p+24,demoRate); put32(p+28,demoRate*2);
  p[32]=2; p[34]=16; memcpy(p+36,"data",4); put32(p+40,demoSamples*2);
  auto* out=reinterpret_cast<int16_t*>(p+44);
  const float freq[]={523.25f,659.25f,783.99f};
  for (unsigned k=0;k<3;++k) {
    const float w=6.2831853f*freq[k]/demoRate;
    for (int j=0;j<int(demoRate);j++) {
      float amp=j<480 ? j/480.f : j<12000 ? 1.f : j<19200 ? (19200-j)/7200.f : 0;
      *out++=int16_t(11000*amp*sinf(w*j));
    }
  }
}
}
