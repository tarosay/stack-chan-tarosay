#pragma once
// Private implementation, included only by WavPlayer.cpp.
#include <algorithm>
#include <stdint.h>
#include <string.h>
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include "src/mp3/minimp3.h"

namespace mp3 {
inline uint32_t be32(const uint8_t* p) {
  return (uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];
}

// A single, per-play PSRAM allocation. No file-sized buffer or frame index.
struct Stream {
  static constexpr unsigned capacity=16384;
  mp3dec_t decoder;
  mp3dec_scratch_t scratch;
  int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
  uint8_t input[capacity];
  uint32_t pos=0, end=0, head=0, avail=0;
  uint32_t hz=0, channels=0, duration=0, frames=0, skip=0;
  uint32_t maxRead=0, maxDecode=0;
  uint64_t samples=0, expected=0;

  template<class Source>
  const char* open(Source& src) {
    mp3dec_init(&decoder);
    end=src.size;
    if (end<4) return "Short MP3";
    uint8_t h[10];
    if (end>=128) {
      if (!src.readAt(end-128,h,3)) return "SD read failed";
      if (!memcmp(h,"TAG",3)) end-=128;  // trailing ID3v1
    }
    // Skip even large cover images without loading the tag into RAM.
    for (unsigned tags=0;end-pos>=10;++tags) {
      if (!src.readAt(pos,h,10)) return "SD read failed";
      if (memcmp(h,"ID3",3)) break;
      if (tags>=8 || h[3]<2 || h[3]>4 || ((h[6]|h[7]|h[8]|h[9])&128))
        return "Bad ID3 tag";
      uint32_t n=10+(uint32_t(h[6])<<21)+(h[7]<<14)+(h[8]<<7)+h[9];
      if (h[3]==4 && (h[5]&16)) n+=10;
      if (n>end-pos) return "Short ID3 tag";
      pos+=n;
    }
    return end-pos<4?"No MP3 data":nullptr;
  }
  // Optional Info/Xing header. Trim encoder padding where a LAME-style
  // delay/padding record is present and consistent with the file size.
  bool metadata(const uint8_t* frame,unsigned bytes,unsigned perFrame) {
    const unsigned side=hz>=32000?(channels==1?17:32):(channels==1?9:17);
    const unsigned off=4+side;
    if (bytes<off+8) return false;
    const uint8_t* p=frame+off;
    if (memcmp(p,"Xing",4) && memcmp(p,"Info",4)) return false;
    unsigned flags=be32(p+4);
    if (!(flags&1) || bytes<off+12) return true;
    uint32_t count=be32(p+8);
    if (!count || count>(end-pos)/4) return true;
    uint64_t total=uint64_t(count)*perFrame;
    unsigned enc=off+12+((flags&2)?4:0)+((flags&4)?100:0)+((flags&8)?4:0);
    if (bytes>=enc+24 && (!memcmp(frame+enc,"LAME",4) ||
        !memcmp(frame+enc,"Lavc",4) || !memcmp(frame+enc,"Lavf",4))) {
      auto* d=frame+enc+21;
      unsigned delay=(d[0]<<4)+(d[1]>>4), padding=((d[1]&15)<<8)+d[2];
      if (padding>=529 && delay+padding<total) {
        skip=delay+529; // MPEG Layer III decoder delay
        total-=delay+padding;
        expected=total;
      }
    }
    duration=uint32_t(total*1000/hz);
    return true;
  }
  bool finished() const {return pos==end || (expected && samples==expected);}
  // Produce at most one frame of mono PCM16. A metadata-only frame yields n=0.
  template<class Source,class Stop>
  const char* next(Source& src,const Stop& stop,unsigned& n) {
    n=0;
    if (stop) return "Stopped";
    // Fill the window before playback. Afterwards add just 4 KiB per
    // refill so the SD card and display can take turns on the SPI bus.
    if ((!avail || head>=4096) && end-pos>avail) {
      if (avail) {
        memmove(input+head-4096,input+head,avail);
        head-=4096;
      } else head=0;
      const unsigned target=std::min<uint32_t>(capacity-head,end-pos);
      while (avail<target) {
        if (stop) return "Stopped";
        unsigned len=std::min<uint32_t>(4096,target-avail);
        uint32_t t=micros();
        if (!src.readAt(pos+avail,input+head+avail,len)) return "SD read failed";
        maxRead=std::max(maxRead,uint32_t(micros()-t));
        avail+=len;
      }
    }
    const uint8_t* start=input+head;
    mp3dec_frame_info_t info{};
    uint32_t t=micros();
    int got=mp3dec_decode_frame(&decoder,start,int(avail),pcm,&info,&scratch);
    maxDecode=std::max(maxDecode,uint32_t(micros()-t));
    if (info.frame_bytes<=0 || unsigned(info.frame_bytes)>avail) return "Bad MP3 length";
    if (info.layer && info.layer!=3) return "Need Layer III";
    if (!got || info.frame_offset) {
      if (frames && avail==end-pos && (!expected || samples==expected)) {
        if ((avail>=8 && !memcmp(start,"APETAGEX",8)) ||
            std::all_of(start,start+avail,[](uint8_t v){return v==0;})) {
          pos=end;return nullptr;
        }
      }
      return "Bad MP3 frame";
    }
    if (info.hz<8000 || info.hz>48000 || (info.channels!=1 && info.channels!=2)
        || got>1152 || got<0) return "Bad MP3 format";
    unsigned used=unsigned(info.frame_bytes);
    pos+=used;head+=used;avail-=used;
    if (!hz) {
      hz=info.hz;channels=info.channels;
      if (metadata(start,used,got)) return nullptr;
      if (info.bitrate_kbps>0)
        duration=uint32_t(uint64_t(end-pos+used)*8/info.bitrate_kbps);
    } else if (hz!=unsigned(info.hz) || channels!=unsigned(info.channels))
      return "MP3 format changed";
    ++frames;
    const unsigned first=std::min<uint32_t>(skip,got);
    skip-=first;
    n=unsigned(got)-first;
    if (expected && expected-samples<n) n=unsigned(expected-samples);
    if (channels==2 || first)
      for (unsigned i=0;i<n;++i) pcm[i]=pcm[(i+first)*channels];
    samples+=n;
    if (pos==end && expected && samples<expected) return "Truncated MP3";
    return nullptr;
  }
};
}
