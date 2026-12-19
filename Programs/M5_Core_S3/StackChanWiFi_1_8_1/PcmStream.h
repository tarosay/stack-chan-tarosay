#pragma once
#include <algorithm>
#include <stdint.h>
#include <string.h>
#include <mutex>
#include <atomic>
#include <cJSON.h>

namespace netpcm {
constexpr unsigned ringBytes=262144, maxChunk=8192, maxSid=63;
struct Storage {uint8_t ring[ringBytes],packet[maxChunk+8+1];};
struct Format {
  uint32_t hz,ch,bytes,chunk;
  bool bufferAll=false;
  uint32_t startBytes() const {
    // Original timed sender: one second of audio, rounded up to a packet.
    // Fast sender: wait for the entire utterance and validate it before sound.
    if (bufferAll) return bytes;
    return std::min<uint32_t>(bytes,((hz*ch*2+chunk-1)/chunk)*chunk);
  }
};
struct Result {uint32_t bytes,packets,duplicates,peak;};
inline uint32_t le(const uint8_t* b,unsigned n) {
  uint32_t x=0;
  while (n) x=(x<<8)|b[--n];
  return x;
}
inline bool equal(const cJSON* obj,const char* key,const char* value) {
  auto* p=cJSON_GetObjectItemCaseSensitive(obj,key);
  return cJSON_IsString(p) && strcmp(p->valuestring,value)==0;
}
inline uint32_t number(const cJSON* obj,const char* key) {
  auto* p=cJSON_GetObjectItemCaseSensitive(obj,key);
  if (!cJSON_IsNumber(p) || !(p->valuedouble>=0 && p->valuedouble<=2147483647.0)) return UINT32_MAX;
  uint32_t n=uint32_t(p->valuedouble);
  return n==p->valuedouble?n:UINT32_MAX;
}

// MQTT task writes and the audio task reads. No speaker, network, logging
// or timeout waits while the ring mutex is held.
class Stream {
  std::mutex lock;
  char sid[maxSid+1]{};
  bool open=false,claimed=false,complete=false;
  Format fmt{};
  Result stats{};
  uint32_t read=0,last=0;
  const char* fail(const char* why) {fault.store(why);return why;}
public:
  std::atomic<const char*> fault{nullptr};
  const char* control(const char* id,const cJSON* j,uint32_t now,bool busy) {
    if (!id[0] || strlen(id)>maxSid || !equal(j,"sid",id)) return "sid mismatch";
    std::lock_guard<std::mutex> guard(lock);
    if (equal(j,"type","begin")) {
      Format f{number(j,"sr"),number(j,"ch"),number(j,"pcmBytes"),number(j,"chunkBytes")};
      if (!equal(j,"codec","pcm16") || number(j,"bits")!=16 || number(j,"seq0")!=0 ||
          f.hz<8000 || f.hz>48000 || (f.ch!=1 && f.ch!=2) ||
          f.chunk<2 || f.chunk>maxChunk || f.chunk%(2*f.ch) ||
          !f.bytes || f.bytes>0x7fffffff || f.bytes%(2*f.ch)) return "invalid begin";
      f.bufferAll=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"bufferAll"));
      if (f.bufferAll && f.bytes>ringBytes) return "bufferAll too large";
      if (!strcmp(id,sid)) {
        if (open && (fmt.hz!=f.hz || fmt.ch!=f.ch || fmt.chunk!=f.chunk || fmt.bytes!=f.bytes))
          return "sid reused";
        return nullptr; // QoS 1 duplicate incl. most recently completed sid
      }
      if (open || busy) return "busy";
      strcpy(sid,id);fmt=f;stats={};read=0;last=now;
      fault=nullptr;open=true;claimed=complete=false;
      return "begin";
    }
    if (!open || strcmp(id,sid) || fault.load()) return nullptr;
    if (equal(j,"type","stop")) return fail("Remote stop");
    if (equal(j,"type","end")) {
      uint32_t chunks=1+(fmt.bytes-1)/fmt.chunk;
      if (number(j,"pcmBytes")!=fmt.bytes || number(j,"chunks")!=chunks ||
          number(j,"lastSeq")!=chunks-1) return fail("Bad end");
      // ctrl and pcm can arrive in either order at the end.
      complete=true;
    }
    return nullptr;
  }
  const char* push(Storage& mem,const char* id,const uint8_t* p,unsigned len,uint32_t now) {
    std::lock_guard<std::mutex> guard(lock);
    if (!open || strcmp(id,sid) || fault.load()) return nullptr;
    if (len<8) return fail("Short packet");
    uint32_t seq=le(p,4),n=le(p+4,2),flags=le(p+6,2);
    if (seq<stats.packets) {++stats.duplicates;return nullptr;}
    if (seq!=stats.packets) return fail("Sequence gap");
    uint32_t left=fmt.bytes-stats.bytes;
    if (!n || n!=len-8 || n!=std::min(fmt.chunk,left) || (flags&~2u) ||
        ((flags&2) && n!=left)) return fail("Bad PCM packet");
    if (stats.bytes-read+n>ringBytes) return fail("Ring overflow");
    unsigned off=stats.bytes%ringBytes,first=std::min<unsigned>(n,ringBytes-off);
    memcpy(mem.ring+off,p+8,first);
    if (n>first) memcpy(mem.ring,p+8+first,n-first);
    stats.bytes+=n;++stats.packets;last=now;
    stats.peak=std::max(stats.peak,stats.bytes-read);
    if (flags&2) complete=true;
    return nullptr;
  }
  bool take(Format& f,uint32_t now,bool busy) {
    std::lock_guard<std::mutex> guard(lock);
    if (!open || claimed) return false;
    if (busy || int32_t(now-last)>=3000) {open=false;return false;}
    f=fmt;claimed=true;return true;
  }
  // 0 = wait. The final block needs all bytes and either LAST or matching end.
  unsigned pull(Storage& mem,uint8_t* dst,uint32_t now) {
    std::lock_guard<std::mutex> guard(lock);
    if (!claimed || fault.load()) return 0;
    uint32_t left=fmt.bytes-read,avail=stats.bytes-read;
    unsigned n=std::min<uint32_t>(4096,left);
    if (avail<n || (!read && avail<fmt.startBytes()) ||
        ((fmt.bufferAll || n==left) && !complete)) {
      if (int32_t(now-last)>=3000) fail("RX timeout");
      return 0;
    }
    unsigned off=read%ringBytes;
    // Always read 4096 bytes except for the tail. 4096 divides ringBytes.
    memcpy(dst,mem.ring+off,n);read+=n;
    return n;
  }
  void disconnected() {
    std::lock_guard<std::mutex> guard(lock);
    if (open && !fault.load() && !(complete && stats.bytes==fmt.bytes)) fail("MQTT disconnected");
  }
  Result close() {
    std::lock_guard<std::mutex> guard(lock);
    open=claimed=false;fault=nullptr;return stats;
  }
};
}
