#pragma once
#include <algorithm>
#include <stdint.h>
#include <string.h>
#include <mutex>
#include <atomic>
#include <cJSON.h>
#include <esp_heap_caps.h>

namespace netpcm {
constexpr unsigned ringBytes=262144, maxChunk=8192, maxSid=63;
constexpr uint32_t maxMp3=1024u*1024u, partBytes=4096;
void notify(const char* id,const char* state,const char* detail=nullptr);
struct Storage {uint8_t ring[ringBytes],packet[maxChunk+8+1];};
struct Format {
  uint32_t hz,ch,bytes,chunk;
  bool bufferAll=false,mp3=false;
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
  // Only a large MP3 needs additional PSRAM. Small ones share the PCM ring.
  uint8_t* extra=nullptr;
  uint8_t seen[32]{};
  char audioId[maxSid+1]{};
  const char* phase="idle";
  const char* reason=nullptr;
  void update(const char* state,const char* detail=nullptr) {
    phase=state;reason=detail;notify(audioId,phase,reason);
  }
  void finishAudio(const char* err) {
    if (extra) {heap_caps_free(extra);extra=nullptr;}
    if (!err) update("done");
    else if (!strcmp(err,"Stopped") || !strcmp(err,"Remote stop")) update("stopped");
    else update("error",err);
  }
  const char* audioControl(const char* id,const cJSON* j,uint32_t now,bool busy) {
    const bool same=!strcmp(audioId,id);
    auto reject=[&](const char* why){notify(id,"error",why);return why;};
    if (equal(j,"type","query")) {
      if (!same) return reject("unknown sid");
      notify(id,phase,reason);return nullptr;
    }
    if (equal(j,"type","begin")) {
      uint32_t bytes=number(j,"bytes");
      if (!equal(j,"codec","mp3") || bytes<4 || bytes>maxMp3 ||
          number(j,"chunkBytes")!=partBytes || number(j,"chunks")!=(bytes+partBytes-1)/partBytes)
        return reject("invalid MP3 begin");
      if (same) {
        if (open && fmt.mp3 && fmt.bytes!=bytes) return reject("sid reused");
        notify(id,phase,reason);return nullptr;
      }
      if (busy || open) {notify(id,"busy");return "busy";}
      if (bytes>ringBytes) {
        extra=(uint8_t*)heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!extra) return reject("No RX PSRAM");
      }
      strcpy(audioId,id);
      fmt={0,0,bytes,partBytes,true,true};stats={};read=0;last=now;
      memset(seen,0,sizeof seen);
      fault=nullptr;open=true;claimed=complete=false;
      update("ready");return "MP3 begin";
    }
    if (!same) return nullptr;
    if (!open || !fmt.mp3) {notify(id,phase,reason);return nullptr;}
    if (equal(j,"type","stop")) return fail("Remote stop");
    if (equal(j,"type","end") && !complete) {
      if (number(j,"bytes")!=fmt.bytes || number(j,"chunks")!=(fmt.bytes+partBytes-1)/partBytes)
        return fail("Bad MP3 end");
      complete=true;
    }
    return nullptr;
  }
public:
  std::atomic<const char*> fault{nullptr};
  const char* control(const char* id,const cJSON* j,uint32_t now,bool busy,bool audio=false) {
    if (!id[0] || strlen(id)>maxSid || !equal(j,"sid",id)) return "sid mismatch";
    std::lock_guard<std::mutex> guard(lock);
    if (audio) return audioControl(id,j,now,busy);
    if (open && fmt.mp3) return "busy";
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
  const char* push(Storage& mem,const char* id,const uint8_t* p,unsigned len,uint32_t now,bool audio=false) {
    std::lock_guard<std::mutex> guard(lock);
    if (!open || fmt.mp3!=audio || strcmp(id,audio?audioId:sid) || fault.load()) return nullptr;
    if (len<8) return fail("Short packet");
    uint32_t seq=le(p,4),n=le(p+4,2),flags=le(p+6,2);
    if (audio) {
      if (seq>=(fmt.bytes+partBytes-1)/partBytes) return fail("Bad MP3 seq");
      uint32_t off=seq*partBytes;
      if (n!=len-8 || n!=std::min<uint32_t>(partBytes,fmt.bytes-off) ||
          flags!=(off+n==fmt.bytes?2u:0u)) return fail("Bad MP3 packet");
      uint8_t mask=uint8_t(1u<<(seq&7));
      if (seen[seq/8]&mask) {++stats.duplicates;return nullptr;}
      memcpy((extra?extra:mem.ring)+off,p+8,n);seen[seq/8]|=mask;
      stats.bytes+=n;++stats.packets;stats.peak=stats.bytes;last=now;
      return nullptr;
    }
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
    if (busy || int32_t(now-last)>=3000) {
      if (fmt.mp3) finishAudio(busy?"Speaker busy":"RX timeout");
      open=false;return false;
    }
    f=fmt;claimed=true;return true;
  }
  // The writer cannot change a marked chunk. Ownership lasts through close().
  const uint8_t* mp3Data(Storage& mem,uint32_t now) {
    std::lock_guard<std::mutex> guard(lock);
    if (!claimed || !fmt.mp3 || fault.load()) return nullptr;
    if (complete && stats.bytes==fmt.bytes) {
      update("received");return extra?extra:mem.ring;
    }
    if (int32_t(now-last)>=3000) fail("RX timeout");
    return nullptr;
  }
  void started() {
    std::lock_guard<std::mutex> guard(lock);
    if (claimed && fmt.mp3) update("started");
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
  Result close(const char* err=nullptr) {
    std::lock_guard<std::mutex> guard(lock);
    if (open && fmt.mp3) finishAudio(err?err:fault.load());
    open=claimed=false;fault=nullptr;return stats;
  }
};
}
